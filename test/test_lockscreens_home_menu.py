"""Check the production Home menu's index round trip with and without OPDS/Plugins."""

import os
from pathlib import Path
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
manager = (ROOT / "src/activities/ActivityManager.h").read_text()
home = (ROOT / "src/activities/home/HomeActivity.h").read_text()
enum = re.search(r"enum class HomeMenuItem\s*\{[^}]+\};", manager)[0]
converters = home[home.index("  static int menuItemToIndex("):home.index("  void onRecentBookSelected(")]
test = """
#include <cassert>
#include <initializer_list>
""" + enum + "\n" + converters + """
int main() {
  using M = HomeMenuItem;
  for (bool librarySlot : {false, true}) {
    int i = 0;
    const std::initializer_list<M> slots = {
        M::FILE_BROWSER, M::LIBRARY, M::OPDS_BROWSER, M::LOCK_SCREENS, M::FILE_TRANSFER, M::SETTINGS_MENU,
    };
    for (const auto slot : slots) {
      if (slot == M::OPDS_BROWSER && !librarySlot) {
        assert(menuItemToIndex(slot, librarySlot) == 0);
        continue;
      }
      assert(menuItemToIndex(slot, librarySlot) == i);
      assert(indexToMenuItem(i, librarySlot) == slot);
      ++i;
    }
    assert(indexToMenuItem(i, librarySlot) == M::NONE);
  }
}
"""
with tempfile.TemporaryDirectory() as work:
    src = Path(work) / "menu.cpp"
    src.write_text(test)
    binary = Path(work) / "menu"
    subprocess.run([os.environ.get("CXX", "c++"), "-std=c++20", "-Werror", str(src), "-o", str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
