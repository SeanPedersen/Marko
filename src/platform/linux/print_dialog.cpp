// The print dialog of org.freedesktop.portal.Print. Speaks just enough of the D-Bus protocol for that one call. Messages are little-endian; every value is aligned to its size, counted from the start of the message.
#include "../print_dialog.h"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace {

constexpr time_t kBusTimeoutSeconds = 2;
constexpr uint32_t kHelloSerial = 1, kPrintSerial = 2;
constexpr size_t kFixedHeader = 16, kMaxMessage = 1u << 20;
enum MessageType : uint8_t { kCall = 1, kReply = 2, kError = 3, kSignal = 4 };
enum HeaderField : uint8_t { kPath = 1, kInterface = 2, kMember = 3, kReplySerial = 5, kDestination = 6, kSignature = 8, kFileCount = 9 };

size_t aligned(size_t at, size_t to) { return (at + to - 1) / to * to; }

class Writer {
public:
    void align(size_t to) { out.resize(aligned(out.size(), to), '\0'); }
    void byte(uint8_t v) { out += (char)v; }
    void u32(uint32_t v) { align(4); out.append(reinterpret_cast<const char *>(&v), sizeof v); }
    void text(std::string_view s) { u32((uint32_t)s.size()); out += s; out += '\0'; }
    void signature(std::string_view s) { byte((uint8_t)s.size()); out += s; out += '\0'; }
    void field(HeaderField code, char type, std::string_view value) {
        align(8);
        byte(code);
        signature({&type, 1});
        if (type == 'g') signature(value);
        else text(value);
    }
    void field(HeaderField code, uint32_t value) { align(8); byte(code); signature("u"); u32(value); }
    void patch(size_t at, uint32_t v) { std::memcpy(out.data() + at, &v, sizeof v); }

    std::string out;
};

struct Call { uint32_t serial; std::string_view destination, path, interface, member, signature; uint32_t files; };

std::string message(const Call &call, std::string_view body) {
    Writer w;
    w.byte('l');
    w.byte(kCall);
    w.byte(0);
    w.byte(1); // protocol version
    w.u32((uint32_t)body.size());
    w.u32(call.serial);
    w.u32(0); // size of the fields, filled in below
    w.field(kPath, 'o', call.path);
    w.field(kInterface, 's', call.interface);
    w.field(kMember, 's', call.member);
    w.field(kDestination, 's', call.destination);
    if (!call.signature.empty()) w.field(kSignature, 'g', call.signature);
    if (call.files) w.field(kFileCount, call.files);
    w.patch(kFixedHeader - 4, (uint32_t)(w.out.size() - kFixedHeader));
    w.align(8);
    return w.out + std::string(body);
}

uint32_t read_u32(std::string_view s, size_t at) {
    uint32_t v = 0;
    if (at + sizeof v <= s.size()) std::memcpy(&v, s.data() + at, sizeof v);
    return v;
}

struct Header { uint32_t reply_serial = 0; std::string_view member; };

Header read_header(std::string_view message) {
    Header out;
    const size_t end = std::min(message.size(), kFixedHeader + read_u32(message, kFixedHeader - 4));
    for (size_t at = kFixedHeader; at + 4 < end;) {
        at = aligned(at, 8);
        if (at + 4 >= end) break;
        const auto code = (uint8_t)message[at];
        const char type = message[at + 2]; // of a signature with one letter
        at += 4;
        if (type == 'u') { if (code == kReplySerial) out.reply_serial = read_u32(message, at); at += 4; continue; }
        const size_t size = type == 'g' ? (uint8_t)message[at] : read_u32(message, at);
        at += type == 'g' ? 1 : 4;
        if (size >= end - std::min(at, end)) break;
        if (code == kMember) out.member = message.substr(at, size);
        at += size + 1;
    }
    return out;
}

bool send_all(int bus, std::string_view data, int file = -1) {
    while (!data.empty()) {
        iovec part{const_cast<char *>(data.data()), data.size()};
        msghdr header{};
        header.msg_iov = &part;
        header.msg_iovlen = 1;
        alignas(cmsghdr) char control[CMSG_SPACE(sizeof(int))] = {};
        if (file >= 0) { // travels with the first byte
            header.msg_control = control;
            header.msg_controllen = sizeof control;
            cmsghdr *attached = CMSG_FIRSTHDR(&header);
            attached->cmsg_level = SOL_SOCKET;
            attached->cmsg_type = SCM_RIGHTS;
            attached->cmsg_len = CMSG_LEN(sizeof(int));
            std::memcpy(CMSG_DATA(attached), &file, sizeof file);
        }
        const ssize_t sent = sendmsg(bus, &header, MSG_NOSIGNAL);
        if (sent < 0 && errno == EINTR) continue;
        if (sent <= 0) return false;
        data.remove_prefix((size_t)sent);
        file = -1;
    }
    return true;
}

int connect_to_bus() {
    const char *variable = getenv("DBUS_SESSION_BUS_ADDRESS"), *runtime = getenv("XDG_RUNTIME_DIR");
    const std::string address = variable && *variable ? variable : "unix:path=" + std::string(runtime ? runtime : "") + "/bus";
    sockaddr_un target{.sun_family = AF_UNIX, .sun_path = {}};
    size_t length = 0;
    for (const std::string_view kind : {"unix:path=", "unix:abstract="}) {
        const size_t at = address.find(kind);
        if (at == address.npos || length) continue;
        const size_t begin = at + kind.size(), size = address.find_first_of(",;", begin) - begin;
        const std::string path = (kind.contains("abstract") ? std::string(1, '\0') : "") + address.substr(begin, size);
        if (path.size() >= sizeof target.sun_path) return -1;
        std::memcpy(target.sun_path, path.data(), path.size());
        length = offsetof(sockaddr_un, sun_path) + path.size() + (kind.contains("abstract") ? 0 : 1);
    }
    const int bus = length ? socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0) : -1;
    if (bus < 0) return -1;
    const timeval timeout{.tv_sec = kBusTimeoutSeconds, .tv_usec = 0};
    setsockopt(bus, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof timeout);
    setsockopt(bus, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof timeout);
    if (connect(bus, reinterpret_cast<const sockaddr *>(&target), (socklen_t)length) == 0) return bus;
    close(bus);
    return -1;
}

bool answers(int bus, std::string_view request, std::string_view expected) {
    if (!send_all(bus, request)) return false;
    std::string line;
    for (char c = 0; line.size() < 512 && c != '\n'; line += c) if (recv(bus, &c, 1, 0) != 1) return false;
    return line.starts_with(expected);
}

bool authenticate(int bus) {
    std::string user;
    for (const char digit : std::to_string(getuid())) { char hex[3]; snprintf(hex, sizeof hex, "%02x", digit); user += hex; }
    return send_all(bus, std::string_view("\0", 1)) && answers(bus, "AUTH EXTERNAL " + user + "\r\n", "OK") && answers(bus, "NEGOTIATE_UNIX_FD\r\n", "AGREE_UNIX_FD") && send_all(bus, "BEGIN\r\n");
}

int memory_file(std::string_view data) {
    const int file = memfd_create("marko-print", MFD_CLOEXEC);
    if (file < 0) return -1;
    for (size_t at = 0; at < data.size();) {
        const ssize_t written = write(file, data.data() + at, data.size() - at);
        if (written < 0 && errno == EINTR) continue;
        if (written <= 0) { close(file); return -1; }
        at += (size_t)written;
    }
    lseek(file, 0, SEEK_SET);
    return file;
}

} // namespace

struct PrintDialog::Native {
    int bus = -1, pdf = -1;
    std::string received;
    Result handle(std::string_view message);
};

PrintDialog::PrintDialog() : native_(std::make_unique<Native>()) {}
PrintDialog::~PrintDialog() { close(); }
intptr_t PrintDialog::handle() const { return native_->bus; }

bool PrintDialog::open(std::string_view pdf, std::string_view title) {
    close();
    native_->pdf = memory_file(pdf);
    native_->bus = native_->pdf < 0 ? -1 : connect_to_bus();
    if (native_->bus < 0) return false;

    Writer body;
    body.text(""); // no parent window
    body.text(title);
    body.u32(0); // the first attached file
    body.u32(0); // no options
    body.align(8);
    const std::string hello = message({kHelloSerial, "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus", "Hello", "", 0}, "");
    const std::string print = message({kPrintSerial, "org.freedesktop.portal.Desktop", "/org/freedesktop/portal/desktop", "org.freedesktop.portal.Print", "Print", "ssha{sv}", 1}, body.out);
    if (authenticate(native_->bus) && send_all(native_->bus, hello)) {
        std::array<char, 1024> greeting; // the bus loses attached files until it has let us in, so its answer comes first
        const ssize_t size = recv(native_->bus, greeting.data(), greeting.size(), 0);
        if (size > 0) native_->received.assign(greeting.data(), (size_t)size);
        if (size > 0 && send_all(native_->bus, print, native_->pdf)) return true;
    }
    native_->received.clear();
    ::close(native_->bus);
    native_->bus = -1;
    return false;
}

void PrintDialog::close() {
    for (int *file : {&native_->bus, &native_->pdf}) {
        if (*file >= 0) ::close(*file);
        *file = -1;
    }
    native_->received.clear();
}

std::string PrintDialog::take_pdf() {
    std::string out;
    if (native_->pdf < 0) return out;
    const off_t size = lseek(native_->pdf, 0, SEEK_END);
    out.resize((size_t)std::max<off_t>(size, 0));
    size_t at = 0;
    for (ssize_t n = 0; at < out.size() && (n = pread(native_->pdf, out.data() + at, out.size() - at, (off_t)at)) > 0;) at += (size_t)n;
    out.resize(at);
    close();
    return out;
}

PrintDialog::Result PrintDialog::update() {
    std::array<char, 4096> buffer;
    while (true) {
        const ssize_t n = recv(native_->bus, buffer.data(), buffer.size(), MSG_DONTWAIT);
        if (n < 0 && errno == EINTR) continue;
        if (n < 0 && errno == EAGAIN) break;
        if (n <= 0) return Result::Failed;
        native_->received.append(buffer.data(), (size_t)n);
    }
    while (native_->received.size() >= kFixedHeader) {
        const size_t size = aligned(kFixedHeader + (size_t)read_u32(native_->received, kFixedHeader - 4), 8) + read_u32(native_->received, 4);
        if (size > kMaxMessage || native_->received[0] != 'l') return Result::Failed;
        if (native_->received.size() < size) break;
        const Result result = native_->handle(std::string_view(native_->received).substr(0, size));
        if (result != Result::Waiting) return result;
        native_->received.erase(0, size);
    }
    return Result::Waiting;
}

PrintDialog::Result PrintDialog::Native::handle(std::string_view message) {
    constexpr uint32_t kEndedOtherwise = 2;
    const Header header = read_header(message);
    if (message[1] == kError && header.reply_serial == kPrintSerial) return Result::Failed;
    if (message[1] != kSignal || header.member != "Response") return Result::Waiting;
    const size_t body = message.size() - read_u32(message, 4);
    return read_u32(message, body) >= kEndedOtherwise ? Result::Failed : Result::Closed;
}
