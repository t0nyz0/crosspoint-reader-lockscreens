"""Exercise GitHub-sized response headers against FreeInk's actual HTTP reader."""

from pathlib import Path
import runpy
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
SDK = ROOT / "freeink-sdk/libs/network/SecureNet"
BASE = SDK / "test/host"
patch = runpy.run_path(str(ROOT / "scripts/patch_freeink_header_line.py"))
header = (ROOT / patch["SDK_HEADER"]).read_bytes()
adjusted = patch["patch_bytes"](header)
assert patch["patch_bytes"](adjusted) == adjusted
source = (BASE / "test_resumable_fetch.cpp").read_text()
extra = r'''
  // GitHub's observed Content-Security-Policy line is 4,204 bytes long.
  const std::string csp = "Content-Security-Policy: ";
  for (const auto [lineLength, otherLength, expected] :
       {std::tuple<size_t, size_t, bool>{4204, 1000, true}, {6145, 0, false}, {4204, 4000, false}}) {
    std::string response = "HTTP/1.1 200 OK\r\n" + csp + std::string(lineLength - csp.size(), 'x') + "\r\n";
    if (otherLength) response += "X-Test: " + std::string(otherLength, 'y') + "\r\n";
    response += "Content-Length: 3\r\n\r\nabc";
    reset({response.c_str()});
    const auto r = get("http://github.invalid/users/example/contributions", sink());
    assert(r.complete == expected);
    assert(body == (expected ? "abc" : ""));
  }
'''
source = "#include <tuple>\n" + source.replace("int main() {", "int main() {\n" + extra, 1)

with tempfile.TemporaryDirectory() as temp:
    tmp = Path(temp)
    (tmp / "SecureHttpClient.h").write_bytes(adjusted)
    (tmp / "ResumableFetch.h").write_bytes((SDK / "include/ResumableFetch.h").read_bytes())
    (tmp / "test.cpp").write_text(source)
    subprocess.run(["c++", "-std=c++17", "-I", str(BASE / "stubs"), "-I", str(tmp),
                    "-I", str(SDK / "include"), str(tmp / "test.cpp"), "-o", str(tmp / "test")], check=True)
    subprocess.run([str(tmp / "test")], check=True)
