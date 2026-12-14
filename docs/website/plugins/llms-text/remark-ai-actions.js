// Injects the AI actions toolbar directly under each doc's title at build time
// by inserting an <AiActions/> node right after the first level-1 heading (or
// Docusaurus's hoisted <header> element). Skips imported fragment partials.
// `AiActions` is registered as a global MDX component (src/theme/MDXComponents).
function remarkAiActions() {
  return (tree, vfile) => {
    const filePath = (vfile && (vfile.path || vfile.history?.[0])) || "";
    if (/(?:^|[\\/])fragment_/.test(filePath)) {
      return;
    }

    const idx = tree.children.findIndex(
      (child) =>
        (child.type === "heading" && child.depth === 1) ||
        (child.type === "mdxJsxFlowElement" && child.name === "header"),
    );
    if (idx === -1) {
      return;
    }

    const node = {
      type: "mdxJsxFlowElement",
      name: "AiActions",
      attributes: [],
      children: [],
    };
    tree.children.splice(idx + 1, 0, node);
  };
}

module.exports = remarkAiActions;
