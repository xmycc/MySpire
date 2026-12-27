from __future__ import annotations

from concurrent.futures import ThreadPoolExecutor
import queue
import re
import subprocess
import threading
from typing import Callable, Iterable, List, Optional, Tuple, TypeVar

from .models import (
    CommandResult,
    HandCardSnapshot,
    MonsterSnapshot,
    PlayerSnapshot,
    StateSnapshot,
    normalize_power_name,
)

T = TypeVar("T")

_RE_KV_INT = re.compile(r"([a-zA-Z]+)=(-?\d+)")
_RE_HP = re.compile(r"hp=(-?\d+)/(-?\d+)")
_RE_ENERGY = re.compile(r"e=(-?\d+)/(-?\d+)")
_RE_OSTY = re.compile(r"osty=(-?\d+)/(-?\d+)")
_RE_ORBS = re.compile(r"orbs=(\d+)/(\d+)(?:\[([^\]]*)\])?")
_RE_ARR = re.compile(r"arr=(\d+)/(\d+)")
_RE_POT = re.compile(r"pot=(\d+)/(\d+)")
_RE_PILE = re.compile(r"pile=(\d+)/(\d+)/(\d+)")
_RE_RELIC = re.compile(r"^([a-zA-Z0-9_]+)(?:\((-?\d+)\))?$")
_RE_MON_LINE = re.compile(
    r"^E\s+(\d+):([^\s]+)\s+hp=(-?\d+)/(-?\d+)\s+b=(-?\d+)\s+int=([^\s]+)(.*)$"
)
_RE_HAND_CARD = re.compile(
    r"^(\d+):([^+\s(]+)(\+)?\((X|-?\d+)(?:\+(\d+)\*)?,([A-Z]+)(?:,d(-?\d+))?(?:,b(-?\d+))?\)(!)?$"
)
_RE_EV_CHOICE = re.compile(r"^(\d+):([^!:]+)(!)?\:(.*)$")
_RE_PW_FIELD = re.compile(r"\bpw=(.+)$")


def parse_powers_field(raw: str) -> dict[str, int]:
    out: dict[str, int] = {}
    if not raw:
        return out
    for part in raw.split(","):
        if ":" not in part:
            continue
        k, v = part.rsplit(":", 1)
        try:
            amt = int(v)
        except ValueError:
            continue
        nk = normalize_power_name(k)
        out[nk] = amt
    return out


def parse_state_block(lines: List[str]) -> Optional[StateSnapshot]:
    snap: Optional[StateSnapshot] = None
    for line in lines:
        if line.startswith("S "):
            snap = StateSnapshot()
            parts = line.split(" | ", 1)
            left = parts[0][2:].split()
            for tok in left:
                if "=" not in tok:
                    continue
                k, v = tok.split("=", 1)
                if k == "ph":
                    snap.phase = v
                elif k == "a":
                    snap.act = int(v)
                elif k == "act":
                    snap.act_id = v
                elif k == "f":
                    snap.floor = int(v.split("/")[0])
                elif k == "asc":
                    snap.asc = int(v)
                elif k == "anc":
                    snap.ancient_id = v
                elif k == "god":
                    snap.god = v == "1"
                elif k == "custom":
                    snap.custom_arena = v == "1"
            if len(parts) == 2:
                right = parts[1]
                rtoks = right.split()
                pl = snap.player
                if rtoks and rtoks[0].startswith("P"):
                    try:
                        pl.uid = int(rtoks[0][1:])
                    except ValueError:
                        pass
                if len(rtoks) >= 2:
                    pl.hero = rtoks[1]
                if m := _RE_HP.search(right):
                    pl.hp, pl.max_hp = int(m.group(1)), int(m.group(2))
                if m := re.search(r"\bb=(-?\d+)", right):
                    pl.blk = int(m.group(1))
                if m := _RE_ENERGY.search(right):
                    pl.energy, pl.max_energy = int(m.group(1)), int(m.group(2))
                if m := re.search(r"\bst=(-?\d+)", right):
                    pl.stars = int(m.group(1))
                if m := _RE_OSTY.search(right):
                    pl.osty_hp, pl.osty_max_hp = int(m.group(1)), int(m.group(2))
                if m := re.search(r"\bforge=(-?\d+)", right):
                    pl.forge = int(m.group(1))
                if m := _RE_ORBS.search(right):
                    pl.orb_count, pl.orb_slots = int(m.group(1)), int(m.group(2))
                    pl.orbs = [x for x in (m.group(3) or "").split(",") if x]
                if m := _RE_ARR.search(right):
                    pl.arrows, pl.max_arrows = int(m.group(1)), int(m.group(2))
                if m := re.search(r"\baim=(-?\d+)", right):
                    pl.aim = int(m.group(1))
                if m := re.search(r"\bg=(-?\d+)", right):
                    pl.gold = int(m.group(1))
                if m := _RE_POT.search(right):
                    pl.potion_count, pl.max_potion_slots = int(m.group(1)), int(m.group(2))
                if m := re.search(r"\brel=([^\s]*)", right):
                    rel_raw = m.group(1)
                    if rel_raw:
                        for item in rel_raw.split(","):
                            rm = _RE_RELIC.match(item)
                            if rm:
                                rid = rm.group(1)
                                cnt = int(rm.group(2)) if rm.group(2) is not None else -1
                                pl.relics[rid] = cnt
                                pl.relic_list.append(rid)
            continue

        if snap is None:
            continue

        if line.startswith("T="):
            if m := re.search(r"^T=(\d+)", line):
                snap.turn = int(m.group(1))
            if m := re.search(r"\bst=([A-Z]+)", line):
                snap.combat_state = m.group(1)
            if m := _RE_PILE.search(line):
                snap.draw_count = int(m.group(1))
                snap.discard_count = int(m.group(2))
                snap.exhaust_count = int(m.group(3))
            if m := re.search(r"\bplayed=(\d+)", line):
                snap.played_this_turn = int(m.group(1))
            if m := re.search(r"\blim=([a-z]+)", line):
                snap.limit_flag = m.group(1)
            if m := _RE_PW_FIELD.search(line):
                snap.player_powers = parse_powers_field(m.group(1))
        elif line.startswith("E "):
            mm = _RE_MON_LINE.match(line)
            if mm:
                idx = int(mm.group(1))
                intent_raw = mm.group(6)
                locked = False
                if intent_raw.endswith("[L]"):
                    locked = True
                    intent_raw = intent_raw[:-3]
                tail = mm.group(7) or ""
                imp = 0
                if im := re.search(r"\bimp=(\d+)", tail):
                    imp = int(im.group(1))
                pws: dict[str, int] = {}
                if pm := _RE_PW_FIELD.search(tail):
                    pws = parse_powers_field(pm.group(1))
                snap.monsters[idx] = MonsterSnapshot(
                    index=idx,
                    def_id=mm.group(2),
                    hp=int(mm.group(3)),
                    max_hp=int(mm.group(4)),
                    blk=int(mm.group(5)),
                    intent=intent_raw,
                    intent_locked=locked,
                    impaled=imp,
                    powers=pws,
                )
        elif line == "H" or line.startswith("H "):
            snap.hand.clear()
            for tok in line[2:].split():
                hm = _RE_HAND_CARD.match(tok)
                if hm:
                    cost_tok = hm.group(4)
                    snap.hand.append(
                        HandCardSnapshot(
                            index=int(hm.group(1)),
                            def_id=hm.group(2),
                            upgraded=bool(hm.group(3)),
                            cost=0 if cost_tok == "X" else int(cost_tok),
                            x_cost=(cost_tok == "X"),
                            star_cost=int(hm.group(5)) if hm.group(5) else 0,
                            target=hm.group(6),
                            preview_dmg=int(hm.group(7)) if hm.group(7) else 0,
                            preview_blk=int(hm.group(8)) if hm.group(8) else 0,
                            unplayable=bool(hm.group(9)),
                        )
                    )
        elif line.startswith("POT "):
            snap.potions.clear()
            for tok in line[4:].split():
                pm = re.match(r"^(\d+):([^(\s]+)\(([A-Z]+)\)$", tok)
                if pm:
                    snap.potions.append((int(pm.group(1)), pm.group(2), pm.group(3)))
        elif line.startswith("PICK "):
            snap.pick_active = True
            if m := re.search(r"n=(\d+)", line):
                snap.pick_count = int(m.group(1))
            if m := re.search(r"p=([a-z0-9]+)", line):
                snap.pick_purpose = m.group(1)
            if " | " in line:
                snap.pick_candidates = line.split(" | ", 1)[1].split()
        elif line.startswith("EVT "):
            if m := re.search(r"id=([^\s]+)", line):
                snap.event_id = m.group(1)
            if m := re.search(r"\bt=(.*)$", line):
                snap.event_title = m.group(1).strip()
        elif line.startswith("DONE "):
            snap.event_done = True
            snap.event_summary = line[5:].strip()
        elif line.startswith("PICK_DECK "):
            if m := re.search(r"op=([a-z]+)", line):
                snap.pick_deck_op = m.group(1)
            if " | " in line:
                snap.pick_deck_cards = line.split(" | ", 1)[1].split()
        elif snap.phase in ("EVT", "NEOW"):
            em = _RE_EV_CHOICE.match(line)
            if em:
                snap.event_choices.append(
                    (int(em.group(1)), em.group(2), not bool(em.group(3)), em.group(4))
                )
    return snap


def format_replay_cmd(cli_exe: str, data_dir: str, commands: List[str]) -> str:
    joined = "; ".join(commands)
    return f'"{cli_exe}" --data "{data_dir}" --god --exec "{joined}"'


class CliWorker:
    """Persistent spire_cli subprocess using read-only cat sentinel framing."""

    def __init__(self, cli_exe: str, data_dir: str, timeout_sec: float = 5.0):
        self.cli_exe = cli_exe
        self.data_dir = data_dir
        self.timeout_sec = timeout_sec
        self._seq = 0
        self._proc: Optional[subprocess.Popen[str]] = None
        self._line_q: "queue.Queue[Optional[str]]" = queue.Queue()
        self._reader: Optional[threading.Thread] = None
        self._start()

    def _start(self) -> None:
        self.close()
        self._line_q = queue.Queue()
        self._proc = subprocess.Popen(
            [self.cli_exe, "--data", self.data_dir, "--god", "--no-prompt"],
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            encoding="utf-8",
            errors="replace",
            bufsize=1,
        )
        proc = self._proc
        q = self._line_q

        def _reader_loop() -> None:
            assert proc.stdout is not None
            try:
                for line in proc.stdout:
                    q.put(line.rstrip("\r\n"))
            finally:
                q.put(None)

        self._reader = threading.Thread(target=_reader_loop, daemon=True)
        self._reader.start()

    def close(self) -> None:
        if self._proc is not None:
            try:
                if self._proc.poll() is None:
                    self._proc.kill()
                    self._proc.wait(timeout=1.5)
            except Exception:
                pass
            self._proc = None

    def send(self, command: str, parse_state: bool = True) -> CommandResult:
        if self._proc is None or self._proc.poll() is not None:
            self._start()
        assert self._proc is not None and self._proc.stdin is not None
        self._seq += 1
        sentinel = f"__SYNC_{self._seq}__"
        expected_end = f"ERR not_found {sentinel}"
        try:
            self._proc.stdin.write(f"{command}\ncat {sentinel}\n")
            self._proc.stdin.flush()
        except Exception as exc:
            self._start()
            return CommandResult(ok=False, err_lines=[f"WRITE_FAIL:{exc}"], crashed=True)

        lines: List[str] = []
        while True:
            try:
                item = self._line_q.get(timeout=self.timeout_sec)
            except queue.Empty:
                self._start()
                return CommandResult(
                    ok=False,
                    err_lines=["TIMEOUT"],
                    raw_lines=lines,
                    crashed=True,
                    timed_out=True,
                )
            if item is None:
                exit_code = self._proc.poll() if self._proc else -1
                self._start()
                return CommandResult(
                    ok=False,
                    err_lines=[f"PROCESS_EOF exit={exit_code}"],
                    raw_lines=lines,
                    crashed=True,
                )
            if item == expected_end:
                break
            lines.append(item)

        ok_lines: List[str] = []
        err_lines: List[str] = []
        ev_tokens: List[str] = []
        state_lines: List[str] = []
        in_state = False

        for ln in lines:
            if ln.startswith("S "):
                in_state = True
                state_lines = [ln]
                continue
            if in_state:
                state_lines.append(ln)
                continue
            if ln.startswith("EV "):
                ev_tokens.extend(ln[3:].split())
            elif ln.startswith("OK"):
                ok_lines.append(ln)
            elif ln.startswith("ERR "):
                err_lines.append(ln)

        state = parse_state_block(state_lines) if (parse_state and state_lines) else None
        ok = not err_lines
        return CommandResult(
            ok=ok,
            ok_lines=ok_lines,
            err_lines=err_lines,
            ev_tokens=ev_tokens,
            state=state,
            raw_lines=lines,
        )

    def query_list(self, what: str) -> List[str]:
        res = self.send(f"ls {what}", parse_state=False)
        return res.raw_lines


class CaseSession:
    """Records every command in a single test case for deterministic replay export."""

    def __init__(self, worker: CliWorker):
        self.worker = worker
        self.commands: List[str] = []
        self.last_state: Optional[StateSnapshot] = None
        self.all_ev_tokens: List[str] = []

    def run(self, cmd: str, record: bool = True) -> CommandResult:
        if record:
            self.commands.append(cmd)
        res = self.worker.send(cmd)
        if res.state is not None:
            self.last_state = res.state
        if res.ev_tokens:
            self.all_ev_tokens.extend(res.ev_tokens)
        return res

    def run_many(self, cmds: Iterable[str]) -> CommandResult:
        joined = "; ".join(cmds)
        for c in cmds:
            self.commands.append(c)
        res = self.worker.send(joined)
        if res.state is not None:
            self.last_state = res.state
        if res.ev_tokens:
            self.all_ev_tokens.extend(res.ev_tokens)
        return res

    def auto_resolve_picks(self, max_picks: int = 4) -> CommandResult:
        last = CommandResult(ok=True, state=self.last_state)
        for _ in range(max_picks):
            st = self.last_state
            if st is None or not st.pick_active:
                break
            n = max(1, min(st.pick_count, len(st.pick_candidates)))
            if not st.pick_candidates:
                break
            picks = " ".join(str(i) for i in range(n))
            last = self.run(f"k {picks}")
            if last.crashed:
                break
        return last

    def replay_cmd(self) -> str:
        return format_replay_cmd(self.worker.cli_exe, self.worker.data_dir, self.commands)


class CliWorkerPool:
    """Thread-safe pool using one persistent CliWorker per worker thread."""

    def __init__(self, cli_exe: str, data_dir: str, workers: int = 6, timeout_sec: float = 5.0):
        self.cli_exe = cli_exe
        self.data_dir = data_dir
        self.workers = max(1, workers)
        self.timeout_sec = timeout_sec
        self._tls = threading.local()
        self._all: List[CliWorker] = []
        self._lock = threading.Lock()

    def _get_worker(self) -> CliWorker:
        w = getattr(self._tls, "worker", None)
        if w is None:
            w = CliWorker(self.cli_exe, self.data_dir, self.timeout_sec)
            self._tls.worker = w
            with self._lock:
                self._all.append(w)
        return w

    def map(self, items: List[T], fn: Callable[[CaseSession, T], Any]) -> List[Any]:
        def _invoke(item: T) -> Any:
            sess = CaseSession(self._get_worker())
            return fn(sess, item)

        if self.workers == 1 or len(items) <= 2:
            return [_invoke(x) for x in items]
        with ThreadPoolExecutor(max_workers=self.workers) as ex:
            return list(ex.map(_invoke, items))

    def close(self) -> None:
        with self._lock:
            for w in self._all:
                w.close()
            self._all.clear()
