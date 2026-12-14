const fs = require("node:fs");

// Only literal keys can be extracted here. Keep manually listed dynamic keys.
const pattern = /(?:\b(?:[Tt]r|localization::Text|Message)\(\s*|\b(?:notifications::Translate|native_notice)\(\s*L?"[^"]*",\s*L)("(?:\\.|[^"\\])*")\s*,\s*L?"/g;
const keys = new Set();
for (const file of fs.readdirSync("src")) {
    if (!/\.(cpp|h|inl)$/.test(file) || ["localization.h", "control_menu.cpp"].includes(file)) continue;
    const source = fs.readFileSync("src/" + file, "utf8");
    for (const match of source.matchAll(pattern)) keys.add(match[1]);
}

const manifest = "tests/translation_keys.inc";
const entries = new Set(fs.readFileSync(manifest, "utf8").trim().split(/\r?\n/));
const missing = [...keys].filter(key => !entries.has(key + ","));
if (process.argv.includes("--update")) {
    for (const key of missing) entries.add(key + ",");
    fs.writeFileSync(manifest, [...entries].join("\n") + "\n");
} else if (missing.length) {
    console.error("Add translations and refresh the test manifest with --update:", missing);
    process.exitCode = 1;
}
console.log(keys.size + " UI strings, " + entries.size + " required keys");
