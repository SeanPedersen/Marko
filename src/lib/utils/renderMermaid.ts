/** Loads Mermaid on demand and applies the theme shared by both diagram views. */
let currentTheme: 'dark' | 'default' | undefined;

export async function renderMermaid(id: string, source: string, isDark: boolean) {
	const { default: mermaid } = await import('mermaid');
	const theme = isDark ? 'dark' : 'default';
	if (currentTheme !== theme) {
		mermaid.initialize({ startOnLoad: false, theme });
		currentTheme = theme;
	}
	return mermaid.render(id, source);
}
