#!/usr/bin/env python3
"""
바뀐 줄에만 clang-format 을 적용한다 (firmware/docs/13 8절)

  python3 tools/format_diff.py            # HEAD 와 다른 줄을 포맷 (작업 트리 · 스테이지 모두)
  python3 tools/format_diff.py --check    # 고치지 않고 차이만 보인다. 차이가 있으면 종료 코드 1
  python3 tools/format_diff.py --base HEAD~1          # 한 커밋 전부터 바뀐 줄
  python3 tools/format_diff.py --check firmware/stm32c5-fw/src/ap   # 경로로 좁히기

파일 전체를 포맷하지 않는다. 바뀐 줄이 든 묶음(빈 줄 사이)만 포맷한다 — 줄맞춤이 묶음 안에서 같이 움직이게.
그 밖의 손으로 맞춘 줄(줄 끝 주석 · 섹션 사이 빈 줄)은 그대로 둔다.
함수 사이 빈 줄은 clang-format 이 맞추지 않는다(SeparateDefinitionBlocks: Leave — 4 줄 구분을 지키려고).
대신 이 스크립트가 `}` 바로 다음 줄에 함수 정의가 오는 곳을 찾아 빈 줄을 넣는다 (--check 는 알리기만).
설정은 프로젝트마다 .clang-format (stm32c5-boot · stm32c5-fw).
SKIP 의 파일(제조사 파일 · 손으로 맞춘 설정 헤더)은 이 스크립트만 건너뛴다.
.clang-format-ignore 로 빼지 않는다 — 에디터에서 사람이 고르고 포맷할 수 있어야 한다.
clang-format 은 CLANG_FORMAT 환경 변수 → PATH → VSCode C/C++ 확장에 든 것 순서로 찾는다.
"""
import argparse
import difflib
import glob
import os
import re
import shutil
import subprocess
import sys

ROOT     = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
EXTS     = (".c", ".h")
SKIP     = ("/src/lib/", "/src/bsp/device/", "/src/bsp/startup/", "/src/hw/hw_def.h")


def find_clang_format():
  path = os.environ.get("CLANG_FORMAT") or shutil.which("clang-format")
  if path:
    return path
  found = sorted(glob.glob(os.path.expanduser("~/.vscode/extensions/ms-vscode.cpptools-*/LLVM/bin/clang-format")))
  if found:
    return found[-1]
  sys.exit("clang-format not found (set CLANG_FORMAT)")


def git(*args):
  return subprocess.run(["git", *args], cwd=ROOT, check=True, capture_output=True, text=True).stdout


def is_target(path):
  return path.endswith(EXTS) and path.startswith("firmware/") and not any(k in path for k in SKIP)


def changed_lines(base, paths):
  """{파일: [(시작, 끝), ...]} — 새 파일은 전체"""
  ranges = {}
  cur    = None

  for line in git("diff", "-U0", "--no-color", "--no-ext-diff", base, "--", *paths).splitlines():
    if line.startswith("+++ "):
      cur = line[6:] if line.startswith("+++ b/") else None
      continue
    m = re.match(r"^@@ -\S+ \+(\d+)(?:,(\d+))? @@", line)
    if m and cur:
      start = int(m.group(1))
      count = int(m.group(2) or "1")
      if count > 0:
        ranges.setdefault(cur, []).append((start, start + count - 1))

  for path in git("ls-files", "--others", "--exclude-standard", "--", *paths).splitlines():
    full = os.path.join(ROOT, path)
    with open(full, encoding="utf-8") as f:
      n = sum(1 for _ in f)
    if n > 0:
      ranges[path] = [(1, n)]

  return {p: r for p, r in ranges.items() if is_target(p)}


def expand_to_block(text, ranges):
  """바뀐 줄 범위를 위아래 빈 줄까지 넓힌다. 한 줄만 고쳐도 그 묶음의 줄맞춤이 어긋나지 않게"""
  lines = text.split("\n")
  out   = []

  for a, b in ranges:
    while a > 1 and lines[a - 2].strip():
      a -= 1
    while b < len(lines) and lines[b].strip():
      b += 1
    out.append((a, b))
  return out


FUNC_DEF = re.compile(r"^[A-Za-z_][\w \*]*\b\w+\s*\([^;]*\)\s*$")


def fix_blank_between_functions(text):
  """`}` 다음 줄이 함수 정의 첫 줄(다음 줄이 `{`)이면 빈 줄을 넣는다. (고친 글, 찾은 줄 번호들)"""
  lines = text.split("\n")
  out   = []
  found = []

  for i, line in enumerate(lines):
    if (i > 0 and lines[i - 1] == "}" and FUNC_DEF.match(line)
        and i + 1 < len(lines) and lines[i + 1] == "{"):
      out.append("")
      found.append(i + 1)
    out.append(line)
  return "\n".join(out), found


def main():
  parser = argparse.ArgumentParser(description="clang-format changed lines only")
  parser.add_argument("--base", default="HEAD", help="compare against this revision (default HEAD)")
  parser.add_argument("--check", action="store_true", help="show diff only, exit 1 if anything would change")
  parser.add_argument("paths", nargs="*", help="limit to these paths (relative to repo root or absolute)")
  args = parser.parse_args()

  clang_format = find_clang_format()
  paths        = [os.path.relpath(os.path.abspath(p), ROOT) for p in args.paths] or ["firmware"]
  files        = changed_lines(args.base, paths)
  n_changed    = 0

  for path, ranges in sorted(files.items()):
    full = os.path.join(ROOT, path)

    with open(full, encoding="utf-8") as f:
      before = f.read()
    lines = [f"--lines={a}:{b}" for a, b in expand_to_block(before, ranges)]
    after = subprocess.run([clang_format, "--style=file", f"--assume-filename={full}", *lines],
                           input=before, check=True, capture_output=True, text=True).stdout
    after, found = fix_blank_between_functions(after)
    for n in found:
      print(f"{path}:{n}: no blank line between functions", file=sys.stderr)
    if after == before:
      continue

    n_changed += 1
    if args.check:
      sys.stdout.writelines(difflib.unified_diff(before.splitlines(True), after.splitlines(True),
                                                 f"a/{path}", f"b/{path}"))
    else:
      with open(full, "w", encoding="utf-8") as f:
        f.write(after)
      print(f"formatted: {path}")

  print(f"{len(files)} files checked, {n_changed} {'need format' if args.check else 'formatted'}",
        file=sys.stderr)
  return 1 if (args.check and n_changed) else 0


if __name__ == "__main__":
  sys.exit(main())
