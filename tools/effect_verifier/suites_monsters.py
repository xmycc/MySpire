from __future__ import annotations

import json
import math
import pathlib
import re
import time
from typing import Any, Dict, List, Optional, Tuple

from .cli_driver import CaseSession
from .models import CaseStatus, TestCaseResult, normalize_power_name, resolve_builtin_power_key


def load_monsters(data_dir: pathlib.Path) -> List[Dict[str, Any]]:
    return json.loads((data_dir / "monsters.json").read_text(encoding="utf-8"))


def _calc_expected_dmg(base: int, m_str: int, m_weak: bool, p_vuln: bool) -> int:
    d = max(0, base + m_str)
    if m_weak:
        d = int(math.floor(d * 0.75))
    if p_vuln:
        d = int(math.floor(d * 1.5))
    return max(0, d)


def _intent_primitives() -> List[Dict[str, Any]]:
    return [
        {"id": "atk", "cmd": "atk 12", "exp_dmg": 12},
        {"id": "atk_multi", "cmd": "atk 5 3", "exp_dmg": 15},
        {"id": "atkdef", "cmd": "atkdef 8 10", "exp_dmg": 8, "exp_mblk": 10},
        {"id": "atkdeb", "cmd": "atkdeb 7 Weak 2", "exp_dmg": 7, "exp_ppw": ("Weak", 2)},
        {"id": "atkbuf", "cmd": "atkbuf 7 Strength 3", "exp_dmg": 7, "exp_mpw": ("Strength", 3)},
        {"id": "def", "cmd": "def 15", "exp_mblk": 15},
        {"id": "defbuf", "cmd": "defbuf 10 Strength 2", "exp_mblk": 10, "exp_mpw": ("Strength", 2)},
        {"id": "buf", "cmd": "buf Ritual 3", "exp_mpw": ("Ritual", 3)},
        {"id": "deb", "cmd": "deb Vulnerable 2", "exp_ppw": ("Vulnerable", 2)},
        {"id": "sdeb", "cmd": "sdeb Frail 3", "exp_ppw": ("Frail", 3)},
        {"id": "status", "cmd": "status dazed 2", "exp_disc_add": 2},
        {"id": "status_atk", "cmd": "status burn 1 6", "exp_dmg": 6, "exp_disc_add": 1},
        {"id": "slp", "cmd": "slp", "exp_noop": True},
        {"id": "stun", "cmd": "stun", "exp_noop": True},
        {"id": "unk", "cmd": "unk", "exp_noop": True},
        {"id": "esc", "cmd": "esc", "exp_escape": True},
        {"id": "vuln_weak_math", "cmd": "atk 10", "pre": ["god mbuff 0 Strength =4", "god mdebuff 0 Weak =2", "god debuff Vulnerable =2"], "exp_dmg": _calc_expected_dmg(10, 4, True, True)},
        {"id": "artifact_blocks_deb", "cmd": "deb Weak 2", "pre": ["god buff Artifact =1"], "exp_art_block": True},
    ]


def build_monster_items(data_dir: pathlib.Path) -> List[Tuple[str, Any]]:
    items: List[Tuple[str, Any]] = []
    for prim in _intent_primitives():
        items.append(("intent_prim", prim))
    for mon in load_monsters(data_dir):
        if mon.get("aiMode") != "builtin" and (mon.get("moves") or []):
            items.append(("decl_mon", mon))
        else:
            items.append(("builtin_mon", mon))
    # Special mechanic verification cases
    for sp in ("lagavulin_wake", "slime_boss_split", "the_guardian_modeshift", "awakened_one_revive", "exploder_boom", "transient_fading", "fungi_beast_spore", "gremlin_nob_enrage", "time_eater_warp"):
        items.append(("special", sp))
    return items


def _run_intent_prim(sess: CaseSession, prim: Dict[str, Any]) -> TestCaseResult:
    t0 = time.perf_counter()
    pid = prim["id"]
    case_id = f"intent:{pid}"

    def fin(st: CaseStatus, msg: str, exp: str = "", act: str = "") -> TestCaseResult:
        return TestCaseResult(
            case_id=case_id,
            suite="monsters",
            entity_id=pid,
            name=f"Intent primitive: {prim['cmd']}",
            status=st,
            summary=msg,
            expected=exp,
            actual=act,
            commands=list(sess.commands),
            replay_cmd=sess.replay_cmd(),
            duration_ms=(time.perf_counter() - t0) * 1000.0,
        )

    setup = [
        f"n i INT_{pid}",
        "god rel clear",
        "god arena jaw_worm@200",
        "god hp 150 200",
        "god blk p 0",
        "god clear all",
        f"god intent 0 {prim['cmd']} --lock",
    ]
    if prim.get("pre"):
        setup.extend(prim["pre"])
    sr = sess.run_many(setup)
    if sr.crashed or not sr.ok or not sr.state:
        return fin(CaseStatus.CRASH if sr.crashed else CaseStatus.FAIL, f"Setup failed: {sr.err_lines}")
    before = sr.state
    eot = sess.run("e")
    if eot.crashed or not eot.ok or not eot.state:
        return fin(CaseStatus.CRASH if eot.crashed else CaseStatus.FAIL, f"EOT failed: {eot.err_lines}")
    after = eot.state
    hp_lost = before.player.hp - after.player.hp
    m0_a = after.monsters.get(0)
    fails: List[str] = []

    if "exp_dmg" in prim and hp_lost != prim["exp_dmg"]:
        fails.append(f"hp_lost want={prim['exp_dmg']} got={hp_lost}")
    if "exp_mblk" in prim and (not m0_a or m0_a.blk != prim["exp_mblk"]):
        fails.append(f"m0.blk want={prim['exp_mblk']} got={m0_a.blk if m0_a else '?'}")
    if "exp_mpw" in prim:
        k, v = prim["exp_mpw"]
        got = m0_a.powers.get(normalize_power_name(k), 0) if m0_a else 0
        if got < v:
            fails.append(f"m0.{k} want>={v} got={got}")
    if "exp_ppw" in prim:
        k, v = prim["exp_ppw"]
        got = after.player_power(k)
        if got < v:
            fails.append(f"p.{k} want>={v} got={got}")
    if "exp_disc_add" in prim:
        total_b = before.draw_count + len(before.hand) + before.discard_count
        total_a = after.draw_count + len(after.hand) + after.discard_count
        if total_a - total_b != prim["exp_disc_add"]:
            fails.append(f"cards_added want={prim['exp_disc_add']} got={total_a - total_b}")
    if prim.get("exp_noop"):
        if hp_lost != 0 or (m0_a and m0_a.blk != 0):
            fails.append(f"noop intent changed hp_lost={hp_lost}, blk={m0_a.blk if m0_a else 0}")
    if prim.get("exp_escape"):
        if after.phase == "CMB" and 0 in after.monsters:
            return fin(CaseStatus.UNIMPLEMENTED, "Escape intent does not remove fleeing monster in EnemyExecuteIntentAction", "monster flees / combat ends", "monster remains alive")
    if prim.get("exp_art_block"):
        if after.player_power("Weak") != 0 or after.player_power("Artifact") != 0:
            fails.append(f"Artifact did not block Weak: Weak={after.player_power('Weak')}, Art={after.player_power('Artifact')}")

    if fails:
        return fin(CaseStatus.FAIL, "; ".join(fails), str(prim), f"hp_lost={hp_lost}, m0_blk={m0_a.blk if m0_a else None}, ppw={after.player_powers}")
    return fin(CaseStatus.PASS, f"OK ({prim['cmd']})")


def _run_decl_monster(sess: CaseSession, mon: Dict[str, Any]) -> TestCaseResult:
    t0 = time.perf_counter()
    mid = mon["id"]
    name = mon.get("name", mid)
    moves = mon.get("moves") or []
    case_id = f"monster:{mid}"

    def fin(st: CaseStatus, msg: str, exp: str = "", act: str = "", details: Optional[Dict[str, Any]] = None) -> TestCaseResult:
        return TestCaseResult(
            case_id=case_id,
            suite="monsters",
            entity_id=mid,
            name=name,
            status=st,
            summary=msg,
            expected=exp,
            actual=act,
            commands=list(sess.commands),
            replay_cmd=sess.replay_cmd(),
            details=details or {},
            duration_ms=(time.perf_counter() - t0) * 1000.0,
        )

    need_ally = any(mv.get("healAllies") or mv.get("buffAllMonsters") for mv in moves)
    arena_cmd = f"god arena {mid} jaw_worm@100" if need_ally else f"god arena {mid}"
    setup = [f"n i MON_{mid}", "god rel clear", arena_cmd]
    if need_ally:
        setup.extend(["god mhp 1 50 100", "god intent 1 def 0 --lock"])
    sr = sess.run_many(setup)
    if sr.crashed or not sr.ok or not sr.state:
        return fin(CaseStatus.CRASH if sr.crashed else CaseStatus.FAIL, f"Arena spawn failed: {sr.err_lines}")

    m0 = sr.state.monsters.get(0)
    if not m0:
        return fin(CaseStatus.FAIL, f"Monster {mid} missing after spawn")
    min_hp, max_hp = int(mon.get("minHp") or 1), int(mon.get("maxHp") or 999)
    fails: List[str] = []
    if not (min_hp <= m0.hp <= max_hp):
        fails.append(f"spawn hp={m0.hp} out of [{min_hp},{max_hp}]")

    # Verify startPowers applied
    for sp in mon.get("startPowers") or []:
        spk = normalize_power_name(sp.get("power", ""))
        spv = int(sp.get("amount") or 0)
        if spk and spv > 0 and m0.powers.get(spk, 0) < spv:
            fails.append(f"startPower {spk}={spv} missing (got {m0.powers.get(spk, 0)})")

    unimpl_notes: List[str] = []
    for mv_idx, mv in enumerate(moves):
        mv_name = mv.get("name", f"m{mv_idx}")
        intent_kind = mv.get("intent", "Unknown")
        pre_cmds = ["god hp 200 200", "god blk p 0", "god clear all", "god mbuff 0 Strength =0", "god mdebuff 0 Weak =0", "god debuff Vulnerable =0"]
        if need_ally:
            pre_cmds.append("god mhp 1 50 100")
        pr = sess.run_many(pre_cmds + [f"god intent 0 move {mv_idx} --lock"])
        if pr.crashed or not pr.ok or not pr.state:
            fails.append(f"move[{mv_idx}:{mv_name}] setup failed: {pr.err_lines}")
            continue
        b = pr.state
        bm0 = b.monsters.get(0)
        # Re-read player & monster powers because Ritual / CurlUp may persist
        m_str = bm0.powers.get("Strength", 0) if bm0 else 0
        m_weak = (bm0.powers.get("Weak", 0) if bm0 else 0) > 0
        p_vuln = b.player_power("Vulnerable") > 0
        eot = sess.run("e")
        if eot.crashed or not eot.ok or not eot.state:
            return fin(CaseStatus.CRASH if eot.crashed else CaseStatus.FAIL, f"Crash on move[{mv_idx}:{mv_name}]: {eot.err_lines}")
        a = eot.state
        am0 = a.monsters.get(0)

        # Check damage
        base_dmg = int(mv.get("damage") or 0)
        hits = int(mv.get("hits") or (1 if base_dmg > 0 else 0))
        if base_dmg > 0 and hits > 0:
            want_dmg = _calc_expected_dmg(base_dmg, m_str, m_weak, p_vuln) * hits
            got_dmg = b.player.hp - a.player.hp
            if got_dmg != want_dmg:
                fails.append(f"mv[{mv_idx}:{mv_name}] dmg want={want_dmg} got={got_dmg}")

        # Check block
        blk = int(mv.get("block") or 0)
        if blk > 0 and (not am0 or am0.blk < blk):
            fails.append(f"mv[{mv_idx}:{mv_name}] blk want>={blk} got={am0.blk if am0 else '?'}")

        # Check buffPower (flag unknown powers mapped silently to Strength!)
        bp = mv.get("buffPower") or ""
        ba = int(mv.get("buffAmount") or 0)
        if bp and ba != 0:
            bpk = resolve_builtin_power_key(bp)
            if not bpk:
                fails.append(f"mv[{mv_idx}:{mv_name}] unknown buffPower='{bp}' (unmapped in DeveloperApi::parsePowerId)")
            else:
                got = am0.powers.get(bpk, 0) if am0 else 0
                prev = bm0.powers.get(bpk, 0) if bm0 else 0
                if mv.get("buffAllMonsters"):
                    am1 = a.monsters.get(1)
                    if not am1 or am1.powers.get(bpk, 0) <= (b.monsters[1].powers.get(bpk, 0) if 1 in b.monsters else 0):
                        fails.append(f"mv[{mv_idx}:{mv_name}] buffAllMonsters {bpk} failed on ally")
                elif got < prev + ba:
                    fails.append(f"mv[{mv_idx}:{mv_name}] buff {bpk} want>={prev+ba} got={got}")

        # Check debuffPower (flag unknown powers mapped silently to Strength!)
        dp = mv.get("debuffPower") or ""
        da = int(mv.get("debuffAmount") or 0)
        if dp and da != 0:
            dpk = resolve_builtin_power_key(dp)
            if not dpk:
                fails.append(f"mv[{mv_idx}:{mv_name}] unknown debuffPower='{dp}' (unmapped in DeveloperApi::parsePowerId)")
            else:
                got = a.player_power(dpk)
                prev = b.player_power(dpk)
                if got < prev + da:
                    fails.append(f"mv[{mv_idx}:{mv_name}] debuff {dpk} want>={prev+da} got={got}")

        # Check healAllies
        ha = int(mv.get("healAllies") or 0)
        if ha > 0 and 1 in a.monsters and 1 in b.monsters:
            if a.monsters[1].hp <= b.monsters[1].hp:
                fails.append(f"mv[{mv_idx}:{mv_name}] healAllies({ha}) ally hp={b.monsters[1].hp}->{a.monsters[1].hp}")

        # Check Summon & Escape
        if intent_kind == "Summon":
            if len(a.monsters) <= len(b.monsters):
                unimpl_notes.append(f"mv[{mv_idx}:{mv_name}] Summon spawned 0 minions")
        elif intent_kind == "Escape":
            if 0 in a.monsters:
                unimpl_notes.append(f"mv[{mv_idx}:{mv_name}] Escape did not flee")

        # Check statusCardId
        sc = mv.get("statusCardId") or ""
        sc_cnt = int(mv.get("statusCount") or 0)
        if sc and sc_cnt > 0:
            tot_b = b.draw_count + len(b.hand) + b.discard_count
            tot_a = a.draw_count + len(a.hand) + a.discard_count
            if tot_a - tot_b < sc_cnt:
                fails.append(f"mv[{mv_idx}:{mv_name}] statusCard {sc}x{sc_cnt} added={tot_a - tot_b}")

    if fails:
        return fin(CaseStatus.FAIL, "; ".join(fails[:4]), f"{len(moves)} moves ok", "; ".join(fails), {"all_fails": fails, "unimpl": unimpl_notes})
    if unimpl_notes:
        return fin(CaseStatus.UNIMPLEMENTED, "; ".join(unimpl_notes))
    return fin(CaseStatus.PASS, f"OK: spawn HP [{min_hp},{max_hp}] & all {len(moves)} moves verified")


def _run_builtin_monster(sess: CaseSession, mon: Dict[str, Any]) -> TestCaseResult:
    t0 = time.perf_counter()
    mid = mon["id"]
    name = mon.get("name", mid)
    case_id = f"monster:{mid}"

    def fin(st: CaseStatus, msg: str, exp: str = "", act: str = "") -> TestCaseResult:
        return TestCaseResult(
            case_id=case_id,
            suite="monsters",
            entity_id=mid,
            name=name,
            status=st,
            summary=msg,
            expected=exp,
            actual=act,
            commands=list(sess.commands),
            replay_cmd=sess.replay_cmd(),
            duration_ms=(time.perf_counter() - t0) * 1000.0,
        )

    sr = sess.run_many([f"n i BMON_{mid}", "god rel clear", f"god arena {mid}"])
    if sr.crashed or not sr.ok or not sr.state:
        return fin(CaseStatus.CRASH if sr.crashed else CaseStatus.FAIL, f"Spawn failed: {sr.err_lines}")
    m0 = sr.state.monsters.get(0)
    if not m0:
        return fin(CaseStatus.FAIL, "Monster missing after spawn")
    min_hp, max_hp = int(mon.get("minHp") or 1), int(mon.get("maxHp") or 999)
    fails: List[str] = []
    if not (min_hp <= m0.hp <= max_hp):
        fails.append(f"spawn hp={m0.hp} out of [{min_hp},{max_hp}]")

    intents_seen: List[str] = []
    for _ in range(4):
        pre = sess.run_many(["god hp 200 200", "god blk p 0"])
        if pre.crashed or not pre.state:
            break
        b = pre.state
        if b.phase != "CMB" or 0 not in b.monsters:
            break
        intent_str = b.monsters[0].intent
        intents_seen.append(intent_str)
        eot = sess.run("e")
        if eot.crashed or not eot.state:
            return fin(CaseStatus.CRASH if eot.crashed else CaseStatus.FAIL, f"Crash on intent {intent_str}: {eot.err_lines}")
        a = eot.state
        # Check visible ATK contract (account for Burn card damage in hand at EOT: dmg:P1:-2)
        am = re.match(r"^ATK(\d+)(?:x(\d+))?", intent_str)
        if am:
            dmg_each = int(am.group(1))
            hits = int(am.group(2)) if am.group(2) else 1
            want = dmg_each * hits
            got = b.player.hp - a.player.hp
            burn_count = sum(1 for hc in b.hand if hc.def_id == "burn")
            burn_dmg = burn_count * 2
            if want > 0 and got != want and got != want + burn_dmg:
                if 0 in a.monsters:
                    fails.append(f"intent {intent_str} dmg want={want} got={got} (burn={burn_dmg})")
        # Check DEF contract
        dm = re.search(r"DEF(\d+)", intent_str)
        if dm and 0 in a.monsters:
            want_b = int(dm.group(1))
            if a.monsters[0].blk < want_b:
                fails.append(f"intent {intent_str} blk want>={want_b} got={a.monsters[0].blk}")

    if fails:
        return fin(CaseStatus.FAIL, "; ".join(fails[:3]), f"intents={intents_seen}", "; ".join(fails))
    return fin(CaseStatus.PASS, f"OK: {len(intents_seen)} turns ({', '.join(intents_seen)})")


def _run_special_monster_mech(sess: CaseSession, mech_id: str) -> TestCaseResult:
    t0 = time.perf_counter()
    case_id = f"monster_mech:{mech_id}"

    def fin(st: CaseStatus, msg: str, exp: str = "", act: str = "") -> TestCaseResult:
        return TestCaseResult(
            case_id=case_id,
            suite="monsters",
            entity_id=mech_id,
            name=f"Special mech: {mech_id}",
            status=st,
            summary=msg,
            expected=exp,
            actual=act,
            commands=list(sess.commands),
            replay_cmd=sess.replay_cmd(),
            duration_ms=(time.perf_counter() - t0) * 1000.0,
        )

    if mech_id == "lagavulin_wake":
        sr = sess.run_many(["n i SM_LAG", "god rel clear", "god arena lagavulin@110", "god e 5", "god clear hand", "god card strike_r 1 hand", "p 0 0"])
        if sr.crashed or not sr.state or 0 not in sr.state.monsters:
            return fin(CaseStatus.FAIL, "Failed lagavulin hit")
        m = sr.state.monsters[0]
        if m.powers.get("Sleeping", 0) == 0:
            note = " (note: Metallicize retained after wake)" if m.powers.get("Metallicize", 0) > 0 else ""
            return fin(CaseStatus.PASS, f"Lagavulin woke up on hit{note}")
        return fin(CaseStatus.FAIL, "Lagavulin stayed asleep after damage", "Sleeping=0", str(m.powers))

    if mech_id == "slime_boss_split":
        sr = sess.run_many(["n i SM_SLIME", "god rel clear", "god arena slime_boss@140", "god mhp 0 60 140", "god e 5", "god clear hand", "god card strike_r 1 hand", "p 0 0"])
        if sr.crashed or not sr.state:
            return fin(CaseStatus.FAIL, "Failed slime_boss hit")
        if sr.state.living_monster_count() >= 2:
            return fin(CaseStatus.PASS, f"Slime Boss split into {sr.state.living_monster_count()} slimes")
        return fin(CaseStatus.FAIL, "Slime Boss did not split below 50% HP", ">=2 monsters", f"{sr.state.living_monster_count()}")

    if mech_id == "the_guardian_modeshift":
        sr = sess.run_many(["n i SM_GUARD", "god rel clear", "god arena the_guardian@240", "god e 10", "god buff Strength =30", "god clear hand", "god card strike_r 1 hand", "p 0 0"])
        if sr.crashed or not sr.state or 0 not in sr.state.monsters:
            return fin(CaseStatus.FAIL, "Failed guardian hit")
        m = sr.state.monsters[0]
        if m.powers.get("SharpHide", 0) > 0:
            return fin(CaseStatus.PASS, f"Guardian shifted to defensive mode (SharpHide={m.powers['SharpHide']})")
        return fin(CaseStatus.FAIL, "Guardian did not enter SharpHide mode after ModeShift break", "SharpHide>0", str(m.powers))

    if mech_id == "awakened_one_revive":
        sr = sess.run_many(["n i SM_AWAKE", "god rel clear", "god arena awakened_one@300", "god mhp 0 5 300", "god e 5", "god clear hand", "god card strike_r 1 hand", "p 0 0"])
        if sr.crashed or not sr.state:
            return fin(CaseStatus.FAIL, "Failed awakened_one hit")
        if 0 in sr.state.monsters and sr.state.monsters[0].hp > 100 and sr.state.monsters[0].powers.get("Unawakened", 0) == 0:
            return fin(CaseStatus.PASS, f"Awakened One revived to {sr.state.monsters[0].hp} HP")
        return fin(CaseStatus.FAIL, "Awakened One did not revive properly", "hp>100, Unawakened=0", str(sr.state.monsters.get(0)))

    if mech_id == "exploder_boom":
        sr = sess.run_many(["n i SM_EXP", "god rel clear", "god arena exploder@30", "god mpw 0 Explosive =1", "god hp 100 100", "god blk p 0", "god intent 0 def 0 --lock", "e"])
        if sr.crashed or not sr.state:
            return fin(CaseStatus.FAIL, "Failed exploder EOT")
        if sr.state.player.hp == 70:
            return fin(CaseStatus.PASS, "Exploder dealt 30 dmg and self-destructed")
        return fin(CaseStatus.FAIL, "Exploder explosion mismatch", "hp=70", f"ph={sr.state.phase}, hp={sr.state.player.hp}")

    if mech_id == "transient_fading":
        sr = sess.run_many(["n i SM_TRANS", "god rel clear", "god arena transient@999", "god mpw 0 Fading =1", "god intent 0 def 0 --lock", "e"])
        if sr.crashed or not sr.state:
            return fin(CaseStatus.FAIL, "Failed transient EOT")
        if sr.state.phase != "CMB" or 0 not in sr.state.monsters:
            return fin(CaseStatus.PASS, "Transient died when Fading hit 0")
        return fin(CaseStatus.FAIL, "Transient survived Fading=0", "dead", f"hp={sr.state.monsters[0].hp}")

    if mech_id == "fungi_beast_spore":
        sr = sess.run_many(["n i SM_FUNGI", "god rel clear", "god arena fungi_beast@20 jaw_worm@100", "god mhp 0 1 20", "god e 5", "god clear hand", "god card strike_r 1 hand", "p 0 0"])
        if sr.crashed or not sr.state:
            return fin(CaseStatus.FAIL, "Failed fungi hit")
        if sr.state.player_power("Vulnerable") == 2:
            return fin(CaseStatus.PASS, "Fungi Beast applied 2 Vulnerable on death (SporeCloud)")
        return fin(CaseStatus.FAIL, "SporeCloud did not apply Vulnerable=2", "Vulnerable=2", str(sr.state.player_powers))

    if mech_id == "gremlin_nob_enrage":
        sr = sess.run_many(["n i SM_NOB", "god rel clear", "god arena gremlin_nob@90", "god mpw 0 Enrage =2", "god e 5", "god clear hand", "god card defend_r 1 hand", "p 0"])
        if sr.crashed or not sr.state or 0 not in sr.state.monsters:
            return fin(CaseStatus.FAIL, "Failed nob skill test")
        if sr.state.monsters[0].powers.get("Strength", 0) == 2:
            return fin(CaseStatus.PASS, "Gremlin Nob gained +2 Strength from Enrage on Skill play")
        return fin(CaseStatus.FAIL, "Enrage did not grant +2 Strength", "Strength=2", str(sr.state.monsters[0].powers))

    if mech_id == "time_eater_warp":
        sr = sess.run_many(["n i SM_TIME", "god rel clear", "god arena time_eater@450", "god mpw 0 TimeWarp =1", "god e 5", "god clear hand", "god card defend_r 1 hand", "p 0"])
        if sr.crashed or not sr.state or 0 not in sr.state.monsters:
            return fin(CaseStatus.FAIL, "Failed time eater test")
        m = sr.state.monsters[0]
        if m.powers.get("Strength", 0) == 2 and m.powers.get("TimeWarp", 0) == 12 and (sr.state.limit_flag == "forced" or sr.state.turn >= 2):
            return fin(CaseStatus.PASS, f"TimeWarp reset to 12, granted +2 Str, and forced turn end (T={sr.state.turn})")
        return fin(CaseStatus.FAIL, "TimeWarp did not trigger cleanly", "Str=2,TW=12,forced/T2", f"pw={m.powers}, lim={sr.state.limit_flag}, T={sr.state.turn}")

    return fin(CaseStatus.SKIP, f"Unknown special mech {mech_id}")


def run_monster_item(sess: CaseSession, item: Tuple[str, Any]) -> TestCaseResult:
    kind, payload = item
    if kind == "intent_prim":
        return _run_intent_prim(sess, payload)
    if kind == "decl_mon":
        return _run_decl_monster(sess, payload)
    if kind == "builtin_mon":
        return _run_builtin_monster(sess, payload)
    return _run_special_monster_mech(sess, payload)
