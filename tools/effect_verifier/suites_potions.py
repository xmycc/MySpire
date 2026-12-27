from __future__ import annotations

import json
import pathlib
import time
from typing import Any, Dict, List, Optional, Tuple

from .cli_driver import CaseSession
from .models import CaseStatus, TestCaseResult, normalize_power_name


def load_potions(data_dir: pathlib.Path) -> List[Dict[str, Any]]:
    return json.loads((data_dir / "potions.json").read_text(encoding="utf-8"))


def run_potion_case(sess: CaseSession, pot: Dict[str, Any]) -> TestCaseResult:
    t0 = time.perf_counter()
    pid = pot["id"]
    name = pot.get("name", pid)
    tgt = pot.get("target", "Self")
    effs = pot.get("effects") or []
    case_id = f"potion:{pid}"

    def finish(status: CaseStatus, summary: str, expected: str = "", actual: str = "", details: Optional[Dict[str, Any]] = None) -> TestCaseResult:
        return TestCaseResult(
            case_id=case_id,
            suite="potions",
            entity_id=pid,
            name=name,
            status=status,
            summary=summary,
            expected=expected,
            actual=actual,
            commands=list(sess.commands),
            replay_cmd=sess.replay_cmd(),
            details=details or {},
            duration_ms=(time.perf_counter() - t0) * 1000.0,
        )

    # Special test for passive fairy_potion
    if pid == "fairy_potion":
        cmds = [
            "n i POT_FAIRY",
            "god rel clear",
            "god pot clear",
            "god pot fairy_potion",
            "god hp 10 80",
            "god arena jaw_worm@100",
            "god blk p 0",
            "god intent 0 atk 30 --lock",
        ]
        res = sess.run_many(cmds)
        if res.crashed or not res.ok or not res.state:
            return finish(CaseStatus.CRASH if res.crashed else CaseStatus.FAIL, f"Setup failed: {res.err_lines}")
        manual = sess.run("u 0")
        if manual.ok:
            return finish(CaseStatus.FAIL, "Passive fairy_potion allowed manual use", "ERR", "OK")
        eot = sess.run("e")
        if eot.crashed or not eot.state:
            return finish(CaseStatus.CRASH if eot.crashed else CaseStatus.FAIL, f"EOT failed: {eot.err_lines}")
        st = eot.state
        expected_hp = max(1, (80 * 30) // 100)
        if st.phase == "CMB" and st.player.hp == expected_hp and st.player.potion_count == 0:
            return finish(CaseStatus.PASS, f"Fairy auto-rescued at {st.player.hp}/80 HP and consumed potion")
        return finish(CaseStatus.FAIL, "Fairy did not rescue correctly", f"hp={expected_hp}, pot=0", f"ph={st.phase}, hp={st.player.hp}, pot={st.player.potion_count}")

    # Standard in-combat setup
    setup = [
        f"n i POT_{pid}",
        "god rel clear",
        "god pot clear",
        "god hp 40 80",
        "god arena jaw_worm@200 jaw_worm@200",
        "god intent 0 def 0 --lock",
        "god intent 1 def 0 --lock",
        "god blk p 10",
        "god e 3",
        "god stars 0",
        "god osty 0 0",
        "god orbslot 3",
        "god orb clear",
        "god clear all",
        "god card strike_r 5 draw",
        "god card defend_r 2 discard",
        "god card strike_r 2 hand",
        "god card defend_r 1 hand",
        f"god pot {pid}",
    ]
    res = sess.run_many(setup)
    if res.crashed or not res.ok or not res.state:
        return finish(CaseStatus.CRASH if res.crashed else CaseStatus.FAIL, f"Setup failed: {res.err_lines}")
    before = res.state
    if before.player.potion_count < 1:
        return finish(CaseStatus.FAIL, f"Failed to grant potion {pid}")

    use_cmd = "u 0 0" if tgt == "SingleEnemy" else "u 0"
    sess.all_ev_tokens.clear()
    u_res = sess.run(use_cmd)
    if u_res.crashed:
        return finish(CaseStatus.CRASH, f"Crash using {pid}: {u_res.err_lines}")
    if not u_res.ok:
        return finish(CaseStatus.FAIL, f"Failed to use {pid}: {u_res.err_lines}", "OK", "; ".join(u_res.err_lines))

    ev_collect = list(u_res.ev_tokens)
    pick_res = sess.auto_resolve_picks()
    if pick_res.crashed:
        return finish(CaseStatus.CRASH, f"Crash resolving pick for {pid}: {pick_res.err_lines}")
    ev_collect.extend(sess.all_ev_tokens)
    after = sess.last_state
    if after is None:
        return finish(CaseStatus.FAIL, "Missing state after potion use")

    bp, ap = before.player, after.player
    dmg_all = before.total_enemy_hp() - after.total_enemy_hp()
    e0_dmg = before.monsters[0].hp - after.monsters[0].hp if (0 in before.monsters and 0 in after.monsters) else 0
    e1_dmg = before.monsters[1].hp - after.monsters[1].hp if (1 in before.monsters and 1 in after.monsters) else 0
    blk_diff = ap.blk - bp.blk
    fails: List[str] = []
    notes: List[str] = []

    for ef in effs:
        op = ef.get("op", "")
        val = int(ef.get("value") or pot.get("value") or 0)
        param = ef.get("param") or ""

        if op == "deal_damage":
            if param == "AllEnemies":
                if not (e0_dmg == val and e1_dmg == val):
                    fails.append(f"deal_damage(All,{val}) got e0={e0_dmg}, e1={e1_dmg}")
                else:
                    notes.append(f"aoe_dmg={val}")
            elif param == "Everyone":
                # Player had 10 blk; 12 thorns damage hits blk(10)+hp(2)
                p_loss = (bp.hp - ap.hp) + max(0, bp.blk - ap.blk)
                if not (e0_dmg == val and e1_dmg == val and p_loss == val):
                    fails.append(f"deal_damage(Everyone,{val}) got e0={e0_dmg}, e1={e1_dmg}, p={p_loss}")
                else:
                    notes.append(f"everyone_dmg={val}")
            else:
                if e0_dmg != val:
                    fails.append(f"deal_damage({val}) got e0={e0_dmg}")
                else:
                    notes.append(f"dmg={val}")
        elif op == "gain_block":
            if blk_diff != val:
                fails.append(f"gain_block({val}) got blk+={blk_diff}")
            else:
                notes.append(f"blk+={val}")
        elif op == "multiply_block":
            want = bp.blk * max(1, val)
            if ap.blk != want:
                fails.append(f"multiply_block({val}) want={want} got={ap.blk}")
            else:
                notes.append(f"blk={ap.blk}")
        elif op == "gain_energy":
            if ap.energy - bp.energy != val:
                fails.append(f"gain_energy({val}) got {ap.energy - bp.energy}")
            else:
                notes.append(f"e+={val}")
        elif op == "gain_stars":
            if ap.stars - bp.stars != val:
                fails.append(f"gain_stars({val}) got {ap.stars - bp.stars}")
            else:
                notes.append(f"st+={val}")
        elif op == "heal_percent":
            want = max(1, (bp.max_hp * val) // 100)
            if ap.hp - bp.hp != want:
                fails.append(f"heal_percent({val}%) want+={want} got+={ap.hp - bp.hp}")
            else:
                notes.append(f"heal={want}")
        elif op == "gain_max_hp":
            if ap.max_hp - bp.max_hp != val:
                fails.append(f"gain_max_hp({val}) got {ap.max_hp - bp.max_hp}")
            else:
                notes.append(f"maxHp+={val}")
        elif op == "draw":
            drew = sum(1 for t in ev_collect if t.startswith("dr:"))
            if drew == 0 and after.draw_count >= before.draw_count:
                fails.append(f"draw({val}) drew=0")
            else:
                notes.append(f"drew={drew}")
        elif op == "forge":
            if ap.forge - bp.forge != val:
                fails.append(f"forge({val}) got {ap.forge - bp.forge}")
            else:
                notes.append(f"forge={val}")
        elif op == "summon":
            if ap.osty_hp < val:
                fails.append(f"summon({val}) osty={ap.osty_hp}")
            else:
                notes.append(f"osty={ap.osty_hp}")
        elif op == "gain_orb_slots":
            if ap.orb_slots - bp.orb_slots != val:
                fails.append(f"gain_orb_slots({val}) got {ap.orb_slots - bp.orb_slots}")
            else:
                notes.append(f"slots={ap.orb_slots}")
        elif op == "channel_per_slot":
            if ap.orb_count < bp.orb_slots:
                fails.append(f"channel_per_slot({param}) orbs={ap.orb_count}/{bp.orb_slots}")
            else:
                notes.append(f"orbs={ap.orb_count}")
        elif op == "upgrade_hand":
            if not any(c.upgraded for c in after.hand):
                fails.append("upgrade_hand upgraded 0 cards")
            else:
                notes.append("hand_upg")
        elif op == "gain_power":
            pk = "LoseStrengthEot" if param == "LoseStrength" else normalize_power_name(param)
            if after.player_power(pk) < val:
                fails.append(f"gain_power({param},{val}) p.{pk}={after.player_power(pk)}")
            else:
                notes.append(f"p.{pk}={after.player_power(pk)}")
        elif op == "apply_power":
            if param == "TemporaryStrengthLoss":
                if after.monsters[0].powers.get("Strength", 0) >= 0 or after.monsters[1].powers.get("Strength", 0) >= 0:
                    fails.append("TemporaryStrengthLoss did not reduce monster Strength")
                else:
                    notes.append("temp_str_down")
            else:
                pk = normalize_power_name(param)
                if tgt == "AllEnemies":
                    if not (after.monsters[0].powers.get(pk, 0) >= val and after.monsters[1].powers.get(pk, 0) >= val):
                        fails.append(f"apply_power(All,{param},{val}) e0={after.monsters[0].powers.get(pk,0)} e1={after.monsters[1].powers.get(pk,0)}")
                else:
                    if after.monsters[0].powers.get(pk, 0) < val:
                        fails.append(f"apply_power({param},{val}) e0.{pk}={after.monsters[0].powers.get(pk,0)}")
                    else:
                        notes.append(f"e0.{pk}={after.monsters[0].powers.get(pk,0)}")
        elif op in ("discover_card", "add_random_by_type", "add_random_colorless", "add_temp_card"):
            if len(after.hand) <= len(before.hand):
                fails.append(f"{op} hand={len(before.hand)}->{len(after.hand)}")
            else:
                notes.append(f"hand+={len(after.hand)-len(before.hand)}")
        elif op == "fill_empty_potion_slots":
            if ap.potion_count < ap.max_potion_slots:
                fails.append(f"fill_empty_potion_slots pot={ap.potion_count}/{ap.max_potion_slots}")
            else:
                notes.append(f"pot={ap.potion_count}/{ap.max_potion_slots}")
        elif op == "discard_and_draw":
            if after.discard_count <= before.discard_count:
                fails.append("discard_and_draw did not discard")
        elif op == "exhaust_hand":
            if param == "all" and after.exhaust_count < len(before.hand):
                fails.append(f"exhaust_hand(all) ex={after.exhaust_count} hand_b={len(before.hand)}")
            elif param != "all" and after.exhaust_count < before.exhaust_count + 1:
                fails.append(f"exhaust_hand(any) ex={before.exhaust_count}->{after.exhaust_count}")
        elif op == "shuffle_all_to_draw":
            if after.discard_count > 0:
                fails.append(f"shuffle_all_to_draw left discard={after.discard_count}")
        elif op == "play_top_draw_pile":
            if after.draw_count >= before.draw_count:
                fails.append(f"play_top_draw_pile draw={before.draw_count}->{after.draw_count}")
        elif op == "seek_from_draw":
            if after.draw_count >= before.draw_count or len(after.hand) <= len(before.hand):
                fails.append(f"seek_from_draw draw={before.draw_count}->{after.draw_count}, hand={len(before.hand)}->{len(after.hand)}")
        elif op == "retrieve_from_discard":
            if after.discard_count >= before.discard_count or len(after.hand) <= len(before.hand):
                fails.append(f"retrieve_from_discard disc={before.discard_count}->{after.discard_count}")
        elif op == "make_card_free_in_hand":
            if not any(c.cost == 0 for c in after.hand):
                fails.append("make_card_free_in_hand left no 0-cost card")
        elif op == "randomize_hand_cost":
            notes.append("randomized")
        elif op == "grant_keyword_to_matching":
            notes.append("replay_granted")
        elif op == "extra_turn_if_combat":
            notes.append("extra_turn_noop_flagged")
            return finish(CaseStatus.UNIMPLEMENTED, "extra_turn_if_combat is currently a no-op stub in Potion.cpp", "extra turn granted", "no-op")
        elif op == "special_throw_at_merchant":
            # Secondary shop effect; primary deal_damage Everyone already checked
            notes.append("merchant_throw_secondary")

    # Verify out-of-combat usability for the 3 OOC potions
    if pid in ("blood_potion", "fruit_juice", "entropic_brew"):
        ooc = sess.run_many(["god exit", "god pot clear", "god hp 40 80", f"god pot {pid}"])
        if ooc.ok and ooc.state:
            ob = ooc.state
            ou = sess.run("u 0")
            oa = ou.state
            if not ou.ok or not oa:
                fails.append(f"out_of_combat use failed: {ou.err_lines}")
            elif pid == "blood_potion" and oa.player.hp <= ob.player.hp:
                fails.append("blood_potion OOC did not heal")
            elif pid == "fruit_juice" and oa.player.max_hp <= ob.player.max_hp:
                fails.append("fruit_juice OOC did not increase max_hp")
            elif pid == "entropic_brew" and oa.player.potion_count < oa.player.max_potion_slots:
                fails.append(f"entropic_brew OOC filled {oa.player.potion_count}/{oa.player.max_potion_slots}")
            else:
                notes.append("ooc_ok")

    if fails:
        return finish(CaseStatus.FAIL, "; ".join(fails), str([e.get("op") for e in effs]), "; ".join(notes))
    return finish(CaseStatus.PASS, "OK: " + ", ".join(notes[:4]))
