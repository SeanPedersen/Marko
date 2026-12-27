"""End-to-end check of context menus, moving files and git. Usage: see window_test.sh."""
from folder_app import *

os.environ.update(GIT_CONFIG_GLOBAL="/dev/null", GIT_CONFIG_NOSYSTEM="1", GIT_AUTHOR_NAME="Test", GIT_AUTHOR_EMAIL="test@example.com", GIT_COMMITTER_NAME="Test", GIT_COMMITTER_EMAIL="test@example.com")
def git(*arguments): return subprocess.run(["git", "-C", folder, *arguments], capture_output=True, text=True, check=True).stdout
make_notes(); git("init", "-q"); git("add", "."); git("commit", "-qm", "start")
p = start(folder); click(80, row(1)); time.sleep(.2)
typed("Hi "); key("s", CTRL); time.sleep(.8); shot("modified"); expect("the edit is saved", read("alpha.md").startswith("# Hi Alpha"), read("alpha.md"))
RIGHT_EDGE = WINDOW_WIDTH - 36 - 220 - 20  # of the text, which leaves room for the outline; file header, from there: find, formatting, print, revert, commit and push, commit
click(RIGHT_EDGE - 26 * 5 - 14 - 13, 56); typed("first"); shot("commit"); d.key(ENTER)
expect("commit", wait_for(lambda: git("log", "-1", "--format=%s").strip() == "first") and not git("status", "--porcelain"), git("log", "--stat"))
time.sleep(.6); typed("Bad "); key("s", CTRL); time.sleep(.8); click(RIGHT_EDGE - 26 * 3 - 14 - 13, 56); shot("revert"); d.key(ENTER); time.sleep(.3); expect("Enter keeps the changes", "Bad" in read("alpha.md"))
click(RIGHT_EDGE - 26 * 3 - 14 - 13, 56); click((WINDOW_WIDTH - 430) // 2 + 16 + 118 + 30, 285 + 150 - 31); shot("reverted"); expect("revert", wait_for(lambda: "Bad" not in read("alpha.md")), read("alpha.md"))
shutil.rmtree(out + "/remote.git", ignore_errors=True)  # of an earlier run
git("init", "-q", "--bare", out + "/remote.git"); git("remote", "add", "origin", out + "/remote.git"); git("push", "-qu", "origin", "HEAD")
def pushed(): return git("log", "-1", "--format=%s", "@{upstream}").strip()
typed("P"); key("s", CTRL); time.sleep(.8); click(RIGHT_EDGE - 26 * 4 - 14 - 13, 56); typed("second"); shot("commit_and_push"); d.key(ENTER)
expect("commit and push", wait_for(lambda: pushed() == "second") and not git("status", "--porcelain"), git("log", "--stat")); time.sleep(.6); shot("pushed")
other = out + "/other"; shutil.rmtree(other, ignore_errors=True); subprocess.run(["git", "clone", "-q", out + "/remote.git", other], check=True)
open(other + "/beta.md", "w").write("# From elsewhere\n"); open(other + "/alpha.md", "a").write("\nadded elsewhere\n")
for arguments in (["commit", "-qam", "third"], ["push", "-q"]): subprocess.run(["git", "-C", other, *arguments], check=True)
git("fetch", "-q"); write("new.txt", "?"); time.sleep(1); shot("behind"); os.remove(folder + "/new.txt"); time.sleep(.6)
click(220 - 8 - 25, 720 - 16); expect("pull", wait_for(lambda: "elsewhere" in read("beta.md")), git("status")); time.sleep(.6); shot("pulled")
typed("Q"); key("s", CTRL); time.sleep(.3); expect("the pulled text is what is edited", "added elsewhere" in read("alpha.md") and "Q" in read("alpha.md"), read("alpha.md"))
click(RIGHT_EDGE - 26 * 5 - 14 - 13, 56); typed("fourth"); d.key(ENTER); expect("a commit alone is not pushed", wait_for(lambda: git("log", "-1", "--format=%s").strip() == "fourth") and pushed() == "third", git("status")); time.sleep(1); shot("ahead")
click(145, 720 - 16); expect("push", wait_for(lambda: pushed() == "fourth"), git("status")); time.sleep(.6); shot("pushed_earlier")
typed("Q"); key("s", CTRL); time.sleep(.3); expect("the reverted text is what is edited", "Bad" not in read("alpha.md") and "Q" in read("alpha.md"), read("alpha.md"))
menu(80, row(2), 4, 1, "tree_menu"); menu(80, row(0), 6, 1); expect("copy and paste into a folder", wait_for(lambda: exists("sub/beta.md")) and exists("beta.md"), os.listdir(folder + "/sub")); time.sleep(.5); shot("pasted")
# rows: sub, deep, beta, gamma, alpha, beta, photo
menu(80, row(4), 3, 1); menu(80, row(1), 6, 1); expect("cut and paste moves", wait_for(lambda: exists("sub/deep/alpha.md") and not exists("alpha.md")), os.listdir(folder)); expect_tabs("the tab follows", "sub/deep/alpha.md")
typed("Z"); key("s", CTRL); time.sleep(.3); expect("and is saved in the new place", "Z" in read("sub/deep/alpha.md") and not exists("alpha.md"))
# rows: sub, deep, alpha, beta, gamma, beta, photo
click(80, row(5), MIDDLE_BUTTON); click(80, row(4), MIDDLE_BUTTON); expect_tabs("three tabs", "sub/deep/alpha.md", "beta.md", "sub/gamma.md")
menu(230, 20, 0, 0, "tab_menu"); typed("renamed"); shot("renaming"); d.key(ENTER); expect("rename keeps the extension", wait_for(lambda: exists("renamed.md")) and not exists("beta.md"), os.listdir(folder)); expect_tabs("in the tab too", "sub/deep/alpha.md", "renamed.md", "sub/gamma.md")
menu(230, 20, 4, 1); expect_tabs("close others", "renamed.md")
# rows: sub, deep, alpha, beta, gamma, photo, renamed
menu(80, row(6), 8, 3); expect("move to trash", wait_for(lambda: os.path.exists(out + "/data/Trash/files/renamed.md")) and not exists("renamed.md"), os.listdir(folder)); expect_tabs("and its tab closes"); shot("trashed")
click(60, 58); shot("folder_menu"); d.key(ESC)
sys.exit(not all(results) or not stop(p))
