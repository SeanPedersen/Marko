/** Shared delimiter rules for single-line inline math. */
export function inlineMathRegex(): RegExp {
	return /(?<!\$)\$(?!\$)([^\s$][^$\n]*?)(?<!\s)\$(?=[\s,.;)]|$)/g;
}
