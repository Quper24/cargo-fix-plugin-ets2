const http = require("node:http");
const fs = require("node:fs");
const os = require("node:os");
const path = require("node:path");
const { spawn } = require("node:child_process");
const { once } = require("node:events");
const assert = require("node:assert/strict");
const test = require("node:test");

test("closing the menu stops the second publish request and offline lookup recovers", async t => {
    const dir = fs.mkdtempSync(path.join(os.tmpdir(), "cargo-window-"));
    t.after(() => fs.rmSync(dir, { recursive: true, force: true }));
    const requests = [];
    let child;
    const server = http.createServer((req, res) => {
        requests.push(req.url);
        if (requests.length !== 1) return res.writeHead(503).end();
        child.stdout.once("data", () => {
            res.writeHead(201, { "Content-Type": "application/json" });
            res.end(JSON.stringify({ token: "A".repeat(43) }));
        });
        child.stdin.end("close\n");
    });
    server.listen(0, "127.0.0.1");
    await once(server, "listening");
    t.after(() => server.close());
    const url = "http://127.0.0.1:" + server.address().port;
    fs.writeFileSync(path.join(dir, "CargoControl.ini"), "[SharedJobs]\r\nServer=" + url + "\r\n");
    async function run(mode) {
        child = spawn(process.argv[2], [dir, mode], { timeout: 15000 });
        const [code] = await once(child, "close");
        assert.equal(code, 0, mode);
    }
    await run("close-publish");
    assert.deepEqual(requests, ["/api/v1/installations"]);
    await run("offline");
    assert.deepEqual(requests, ["/api/v1/installations", "/api/v1/vtcs"]);
    await new Promise(resolve => server.close(resolve));
    await run("offline");
});
