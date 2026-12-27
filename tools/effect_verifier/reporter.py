from __future__ import annotations

import collections
import datetime as dt
import json
import pathlib
from typing import Dict, List

from .models import CaseStatus, TestCaseResult


def write_reports(
    out_dir: pathlib.Path,
    results: List[TestCaseResult],
    elapsed_sec: float,
    determinism_ok: bool | None,
    determinism_note: str,
) -> Dict[str, pathlib.Path]:
    out_dir.mkdir(parents=True, exist_ok=True)
    seq_dir = out_dir / "command_sequences"
    seq_dir.mkdir(parents=True, exist_ok=True)

    by_suite: Dict[str, List[TestCaseResult]] = collections.defaultdict(list)
    for r in results:
        by_suite[r.suite].append(r)

    # Export replayable fixed command sequences per suite
    suite_files: Dict[str, str] = {}
    for suite, items in sorted(by_suite.items()):
        p = seq_dir / f"{suite}.txt"
        lines: List[str] = [
            f"# Automated command-sequence replay script for suite: {suite}",
            f"# Cases: {len(items)}",
            "",
        ]
        for r in items:
            lines.append(f"# [{r.status.value}] {r.case_id} ({r.name}) - {r.summary}")
            lines.extend(r.commands)
            lines.append("")
        p.write_text("\n".join(lines), encoding="utf-8")
        suite_files[suite] = str(p)

    # Summary stats
    overall = collections.Counter(r.status.value for r in results)
    suite_stats: Dict[str, Dict[str, int]] = {}
    for suite, items in sorted(by_suite.items()):
        cnt = collections.Counter(r.status.value for r in items)
        suite_stats[suite] = {
            "total": len(items),
            "PASS": cnt.get("PASS", 0),
            "FAIL": cnt.get("FAIL", 0),
            "UNIMPLEMENTED": cnt.get("UNIMPLEMENTED", 0),
            "SKIP": cnt.get("SKIP", 0),
            "CRASH": cnt.get("CRASH", 0),
        }

    json_path = out_dir / "effect_verification_report.json"
    payload = {
        "generated_at": dt.datetime.now(dt.timezone.utc).astimezone().isoformat(),
        "elapsed_sec": round(elapsed_sec, 2),
        "determinism_ok": determinism_ok,
        "determinism_note": determinism_note,
        "overall": {
            "total": len(results),
            "PASS": overall.get("PASS", 0),
            "FAIL": overall.get("FAIL", 0),
            "UNIMPLEMENTED": overall.get("UNIMPLEMENTED", 0),
            "SKIP": overall.get("SKIP", 0),
            "CRASH": overall.get("CRASH", 0),
        },
        "suites": suite_stats,
        "command_sequences": suite_files,
        "cases": [r.to_dict() for r in results],
    }
    json_path.write_text(json.dumps(payload, ensure_ascii=False, indent=2), encoding="utf-8")

    # Markdown report
    md_path = out_dir / "effect_verification_report.md"
    md: List[str] = [
        "# STS2 自动化全实例结算验证报告",
        "",
        f"- 生成时间：{payload['generated_at']}",
        f"- 总耗时：`{payload['elapsed_sec']}s`",
        f"- 确定性复核：`{'PASS' if determinism_ok else ('FAIL' if determinism_ok is False else 'N/A')}` {determinism_note}",
        f"- 总用例数：`{len(results)}` | PASS: `{overall.get('PASS', 0)}` | FAIL: `{overall.get('FAIL', 0)}` | UNIMPLEMENTED: `{overall.get('UNIMPLEMENTED', 0)}` | SKIP: `{overall.get('SKIP', 0)}` | CRASH: `{overall.get('CRASH', 0)}`",
        "",
        "## 分套件汇总",
        "",
        "| Suite | Total | PASS | FAIL | UNIMPLEMENTED | SKIP | CRASH |",
        "| --- | ---: | ---: | ---: | ---: | ---: | ---: |",
    ]
    for suite, st in suite_stats.items():
        md.append(
            f"| `{suite}` | {st['total']} | {st['PASS']} | {st['FAIL']} | {st['UNIMPLEMENTED']} | {st['SKIP']} | {st['CRASH']} |"
        )

    crashes = [r for r in results if r.status == CaseStatus.CRASH]
    if crashes:
        md.extend(["", "## CRASH / TIMEOUT 列表", ""])
        for r in crashes:
            md.append(f"### `{r.case_id}` — {r.name}")
            md.append(f"- 摘要：{r.summary}")
            md.append(f"- 复现命令：`{r.replay_cmd}`")
            md.append("")

    fails = [r for r in results if r.status == CaseStatus.FAIL]
    md.extend(["", f"## FAIL（实际结算与预期不符，共 {len(fails)} 条）", ""])
    if not fails:
        md.append("无。")
    else:
        for r in fails:
            md.append(f"### `{r.case_id}` — {r.name}")
            md.append(f"- 套件：`{r.suite}` | 摘要：{r.summary}")
            if r.expected:
                md.append(f"- 预期：`{r.expected}`")
            if r.actual:
                md.append(f"- 实际：`{r.actual}`")
            md.append(f"- 单条复现：`{r.replay_cmd}`")
            md.append("")

    unimpl = [r for r in results if r.status == CaseStatus.UNIMPLEMENTED]
    md.extend(["", f"## UNIMPLEMENTED（当前引擎尚未实现结算逻辑，共 {len(unimpl)} 条）", ""])
    for suite in sorted(by_suite.keys()):
        su = [r for r in unimpl if r.suite == suite]
        if not su:
            continue
        md.append(f"### `{suite}` ({len(su)})")
        md.append("")
        md.append("| Case ID | 名称 | 说明 |")
        md.append("| --- | --- | --- |")
        for r in su[:80]:
            md.append(f"| `{r.case_id}` | {r.name} | {r.summary.replace('|', '/')} |")
        if len(su) > 80:
            md.append(f"| ... | 其余 {len(su) - 80} 条见 JSON 报告 | — |")
        md.append("")

    md.extend(["", "## 导出的固定命令序列脚本", ""])
    for suite, path_str in sorted(suite_files.items()):
        md.append(f"- `{suite}`: `{path_str}`")

    md_path.write_text("\n".join(md) + "\n", encoding="utf-8")
    return {"json": json_path, "md": md_path}
