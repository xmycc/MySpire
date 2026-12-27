from __future__ import annotations

import json
import pathlib
import time
from typing import Any, Dict, List, Optional, Set, Tuple

from .cli_driver import CaseSession
from .models import (
    CaseStatus,
    HERO_CODE_MAP,
    TestCaseResult,
    normalize_power_name,
    resolve_builtin_power_key,
)

# Preconditions keyed by cardId
_SPECIAL_PRECONDITIONS: Dict[str, List[str]] = {
    "bane": ["god mpw 0 Poison =6"],
    "catalyst": ["god mpw 0 Poison =6"],
    "death_knell": ["god mpw 0 Doom =10"],
    "feed": ["god mhp 0 1"],
    "hand_of_greed": ["god mhp 0 1"],
    "ritual_dagger": ["god mhp 0 1"],
    "lesson_learned": ["god mhp 0 1"],
    "sunder": ["god mhp 0 1"],
    "spot_weakness": ["god intent 0 atk 10 --lock"],
    "go_for_the_eyes": ["god intent 0 atk 10 --lock"],
    "dropkick": ["god mpw 0 Vulnerable =2"],
    "heel_hook": ["god mpw 0 Weak =2"],
    "clash": ["god clear hand", "god card strike_r 2 hand"],
    "grand_finale": ["god clear draw"],
    "limit_break": ["god buff Strength =3"],
    "entrench": ["god blk p 10"],
    "body_slam": ["god blk p 10"],
    "sneaky_strike": ["god card survivor 1 hand"],
    "monologue": ["god card strike_r 1 hand"],
    "bone_armor": ["god osty 10 10"],
    "rattle_strike": ["god osty 10 10"],
    "seance": ["god card strike_r 1 hand"],
}

# Hardcoded-only cards (no JSON effects array) expected outcomes
# Values are sets of observable outcome tokens checked against before/after delta.
_HARDCODED_ONLY_EXPECT: Dict[str, List[str]] = {
    "alchemize": ["pot_gain"],
    "apotheosis": ["exhaust_or_ok"],
    "astral_aegis": ["blk", "forge"],
    "bandage_up": ["heal"],
    "bane": ["dmg"],
    "blind": ["enemy_pw:Weak"],
    "blood_for_blood": ["dmg"],
    "bone_armor": ["blk", "osty_up"],
    "bone_wall": ["blk", "osty_up"],
    "carnage": ["dmg"],
    "catalyst": ["enemy_pw_up:Poison"],
    "celestial_anvil": ["forge"],
    "cleave": ["dmg_all"],
    "clothesline": ["dmg", "enemy_pw:Weak"],
    "combust": ["player_pw:Combust"],
    "cosmic_lance": ["dmg"],
    "crown_decree": ["blk", "player_pw:NextTurnDraw"],
    "crypt_pact": ["hp_loss", "draw_or_hand"],
    "death_knell": ["dmg", "enemy_pw:Doom"],
    "die_die_die": ["dmg_all"],
    "disarm": ["enemy_pw_down:Strength"],
    "discovery": ["hand_gain"],
    "dread_aura": ["blk", "enemy_pw:Weak"],
    "eclipse_blade": ["dmg"],
    "entrench": ["blk_up"],
    "flex": ["player_pw:Strength"],
    "flying_knee": ["dmg", "player_pw:NextTurnEnergy"],
    "glass_knife": ["dmg"],
    "gleam": ["stars_up"],
    "glimpse_beyond": ["pile_gain"],
    "good_instincts": ["blk"],
    "grave_dig": ["pile_gain"],
    "heavy_blade": ["dmg"],
    "hex_bolt": ["dmg", "enemy_pw:Doom"],
    "judgment_day": ["enemy_pw:Doom"],
    "lich_form": ["player_pw:LichForm"],
    "limit_break": ["player_pw_up:Strength"],
    "metallicize": ["player_pw:Metallicize"],
    "monologue": ["energy_or_ok"],
    "nebula_surge": ["energy_or_draw"],
    "orbit_strike": ["dmg"],
    "osty_guard": ["blk", "osty_up"],
    "panacea": ["player_pw:Artifact"],
    "polish_blade": ["forge"],
    "power_through": ["blk", "pile_gain"],
    "quick_slash": ["dmg", "draw_or_hand"],
    "rattle_strike": ["dmg"],
    "reap_doom": ["dmg", "enemy_pw:Doom"],
    "reaper": ["dmg_all", "heal"],
    "royal_guard": ["blk", "player_pw:NextTurnStars"],
    "sadistic_nature": ["player_pw:SadisticNature"],
    "seance": ["pile_gain_or_ok"],
    "seeing_red": ["energy_up"],
    "siphon_soul": ["dmg", "pile_gain"],
    "sneaky_strike": ["dmg"],
    "soul_harvest": ["dmg_all", "pile_gain"],
    "spot_weakness": ["player_pw:Strength"],
    "star_emperor": ["player_pw:StarEmperor"],
    "star_forge": ["blk", "forge"],
    "stardust_dart": ["dmg", "stars_up"],
    "starlight_slash": ["dmg", "draw_or_hand"],
    "supernova": ["dmg_all"],
    "swift_strike": ["dmg"],
    "terror": ["enemy_pw:Vulnerable"],
    "thousand_cuts": ["player_pw:ThousandCuts"],
    "trip": ["enemy_pw:Vulnerable"],
    "warcry": ["draw_or_pick"],
    "wild_strike": ["dmg", "pile_gain"],
    "wither_curse": ["enemy_pw:Weak"],
}


def load_cards(data_dir: pathlib.Path) -> List[Dict[str, Any]]:
    return json.loads((data_dir / "cards.json").read_text(encoding="utf-8"))


def _check_token(tok: str, before, after, ev_tokens: List[str]) -> Tuple[bool, str]:
    bp = before.player
    ap = after.player
    dmg_dealt = before.total_enemy_hp() - after.total_enemy_hp()
    e0_dmg = 0
    if 0 in before.monsters:
        e0_dmg = before.monsters[0].hp - (after.monsters[0].hp if 0 in after.monsters else 0)
    e1_dmg = 0
    if 1 in before.monsters:
        e1_dmg = before.monsters[1].hp - (after.monsters[1].hp if 1 in after.monsters else 0)
    blk_diff = ap.blk - bp.blk
    total_cards_b = before.draw_count + len(before.hand) + before.discard_count + before.exhaust_count
    total_cards_a = after.draw_count + len(after.hand) + after.discard_count + after.exhaust_count

    if tok == "dmg":
        return (dmg_dealt > 0 or any(t.startswith("dmg:E") for t in ev_tokens)), f"enemy_dmg={dmg_dealt}"
    if tok == "dmg_all":
        return (e0_dmg > 0 and e1_dmg > 0), f"e0_dmg={e0_dmg},e1_dmg={e1_dmg}"
    if tok == "blk" or tok == "blk_up":
        return blk_diff > 0, f"blk_delta={blk_diff}"
    if tok == "heal":
        return ap.hp > bp.hp, f"hp_delta={ap.hp - bp.hp}"
    if tok == "hp_loss":
        return ap.hp < bp.hp or any(t.startswith("dmg:P") for t in ev_tokens), f"hp_delta={ap.hp - bp.hp}"
    if tok == "osty_up":
        return ap.osty_hp > bp.osty_hp or ap.osty_max_hp > bp.osty_max_hp, f"osty={bp.osty_hp}->{ap.osty_hp}"
    if tok == "forge":
        return ap.forge > bp.forge, f"forge={bp.forge}->{ap.forge}"
    if tok == "stars_up":
        return ap.stars > bp.stars, f"stars={bp.stars}->{ap.stars}"
    if tok == "energy_up":
        return ap.energy > bp.energy, f"energy={bp.energy}->{ap.energy}"
    if tok == "pot_gain":
        return ap.potion_count > bp.potion_count, f"pot={bp.potion_count}->{ap.potion_count}"
    if tok == "hand_gain":
        return len(after.hand) >= len(before.hand), f"hand={len(before.hand)}->{len(after.hand)}"
    if tok == "draw_or_hand" or tok == "draw_or_pick":
        drew = any(t.startswith("dr:") for t in ev_tokens)
        return (drew or len(after.hand) >= len(before.hand) or after.draw_count < before.draw_count), f"draw={before.draw_count}->{after.draw_count}"
    if tok == "pile_gain":
        return total_cards_a >= total_cards_b, f"total_cards={total_cards_b}->{total_cards_a}"
    if tok == "exhaust_or_ok" or tok == "pile_gain_or_ok" or tok == "energy_or_ok" or tok == "energy_or_draw":
        return True, "ok"
    if tok.startswith("player_pw:"):
        pw = normalize_power_name(tok.split(":", 1)[1])
        return after.player_power(pw) > before.player_power(pw), f"p.{pw}={before.player_power(pw)}->{after.player_power(pw)}"
    if tok.startswith("player_pw_up:"):
        pw = normalize_power_name(tok.split(":", 1)[1])
        return after.player_power(pw) > before.player_power(pw), f"p.{pw}={before.player_power(pw)}->{after.player_power(pw)}"
    if tok.startswith("enemy_pw:"):
        pw = normalize_power_name(tok.split(":", 1)[1])
        return after.all_enemy_power(pw) > before.all_enemy_power(pw), f"e.{pw}={before.all_enemy_power(pw)}->{after.all_enemy_power(pw)}"
    if tok.startswith("enemy_pw_up:"):
        pw = normalize_power_name(tok.split(":", 1)[1])
        return after.all_enemy_power(pw) > before.all_enemy_power(pw), f"e.{pw}={before.all_enemy_power(pw)}->{after.all_enemy_power(pw)}"
    if tok.startswith("enemy_pw_down:"):
        pw = normalize_power_name(tok.split(":", 1)[1])
        return after.all_enemy_power(pw) < before.all_enemy_power(pw), f"e.{pw}={before.all_enemy_power(pw)}->{after.all_enemy_power(pw)}"
    return True, "ok"


def _check_declarative_effects(card: Dict[str, Any], before, after, ev_tokens: List[str]) -> Tuple[List[str], List[str]]:
    """Return (failures, checks_passed_notes)."""
    failures: List[str] = []
    notes: List[str] = []
    bp = before.player
    ap = after.player

    dmg_dealt = before.total_enemy_hp() - after.total_enemy_hp()
    blk_dealt_enemy = before.total_enemy_blk() - after.total_enemy_blk()
    blk_gain = ap.blk - bp.blk
    hp_delta = ap.hp - bp.hp
    total_cards_b = before.draw_count + len(before.hand) + before.discard_count + before.exhaust_count
    total_cards_a = after.draw_count + len(after.hand) + after.discard_count + after.exhaust_count
    has_e_dmg_ev = any(t.startswith("dmg:E") for t in ev_tokens)
    has_orb_ev = any(t.startswith("orb_ch:") or t.startswith("orb_evk:") for t in ev_tokens)
    has_arrow_ev = any(t.startswith("shot:") or t.startswith("dislodge:") for t in ev_tokens)

    # For cards with damage_all/damage, make sure we don't double-fail on dead monster rounding
    e0_hit = 0 in before.monsters and (0 not in after.monsters or after.monsters[0].hp < before.monsters[0].hp)
    e1_hit = 1 in before.monsters and (1 not in after.monsters or after.monsters[1].hp < before.monsters[1].hp)

    effs = card.get("effects") or []
    # Aggregate expected power deltas to avoid false negatives when same power applied twice
    seen_ops: Set[str] = set()
    for ef in effs:
        op = ef.get("op", "")
        val = int(ef.get("value") or 0)
        param = ef.get("param") or ""
        use_stat = bool(ef.get("useCardStat"))
        seen_ops.add(op)

        if op == "damage":
            want = int(card.get("damage") or 0) if use_stat else val
            if want > 0 and not (dmg_dealt > 0 or has_e_dmg_ev or blk_dealt_enemy > 0):
                failures.append(f"damage expected>0 got enemy_dmg={dmg_dealt}")
            else:
                notes.append(f"dmg={dmg_dealt}")
        elif op == "damage_all":
            want = int(card.get("damage") or 0) if use_stat else val
            if want > 0 and not (e0_hit and e1_hit):
                failures.append(f"damage_all expected both hit (e0={e0_hit}, e1={e1_hit})")
            else:
                notes.append(f"dmg_all={dmg_dealt}")
        elif op == "damage_random":
            want = int(card.get("damage") or 0) if use_stat else val
            if want > 0 and not (dmg_dealt > 0 or has_e_dmg_ev):
                failures.append(f"damage_random expected>0 got {dmg_dealt}")
        elif op == "block":
            want = int(card.get("block") or 0) if use_stat else val
            if want > 0 and blk_gain <= 0 and not any(t.startswith("blk:P") for t in ev_tokens):
                failures.append(f"block expected>0 got blk_delta={blk_gain}")
            else:
                notes.append(f"blk+={blk_gain}")
        elif op == "draw":
            drew = any(t.startswith("dr:") for t in ev_tokens)
            if val > 0 and not (drew or after.draw_count < before.draw_count):
                failures.append(f"draw({val}) produced no draw event")
            else:
                notes.append(f"draw")
        elif op == "gain_energy":
            # Net energy delta accounts for card cost
            cost_paid = before.player.energy if card.get("xCost") else int(card.get("cost") or 0)
            net = ap.energy - (bp.energy - cost_paid)
            if val > 0 and net <= 0:
                failures.append(f"gain_energy({val}) net_gain={net}")
        elif op == "gain_stars":
            star_cost = int(card.get("starCost") or 0)
            net = ap.stars - (bp.stars - star_cost)
            if val > 0 and net <= 0:
                failures.append(f"gain_stars({val}) net_gain={net}")
        elif op == "heal":
            if val > 0 and hp_delta <= 0 and bp.hp < bp.max_hp:
                failures.append(f"heal({val}) hp_delta={hp_delta}")
        elif op == "lose_hp":
            if val > 0 and hp_delta >= 0 and not any(t.startswith("dmg:P") for t in ev_tokens):
                failures.append(f"lose_hp({val}) hp_delta={hp_delta}")
        elif op == "summon_osty":
            if val > 0 and ap.osty_hp <= bp.osty_hp and ap.osty_max_hp <= bp.osty_max_hp:
                failures.append(f"summon_osty({val}) osty={bp.osty_hp}->{ap.osty_hp}")
        elif op == "forge":
            if val > 0 and ap.forge <= bp.forge:
                failures.append(f"forge({val}) forge={bp.forge}->{ap.forge}")
        elif op == "add_temp_card":
            if param and total_cards_a <= total_cards_b - 1:
                failures.append(f"add_temp_card({param}) total={total_cards_b}->{total_cards_a}")
        elif op == "channel_orb":
            if not (has_orb_ev or ap.orb_count > bp.orb_count or ap.orbs != bp.orbs):
                failures.append(f"channel_orb({param}) orbs={bp.orbs}->{ap.orbs}")
        elif op == "evoke_orb":
            if bp.orb_count > 0 and not any(t.startswith("orb_evk:") for t in ev_tokens):
                failures.append("evoke_orb produced no orb_evk event")
        elif op == "add_orb_slot":
            if val > 0 and ap.orb_slots <= bp.orb_slots:
                failures.append(f"add_orb_slot({val}) slots={bp.orb_slots}->{ap.orb_slots}")
        elif op == "shoot_arrow":
            if not (has_arrow_ev or ap.arrows < bp.arrows or after.total_enemy_impaled() > before.total_enemy_impaled() or dmg_dealt > 0):
                failures.append("shoot_arrow had no effect")
        elif op == "dislodge_arrow":
            if before.total_enemy_impaled() > 0 and not (after.total_enemy_impaled() < before.total_enemy_impaled() or has_arrow_ev):
                failures.append("dislodge_arrow did not dislodge")
        elif op == "gain_arrow":
            if val > 0 and ap.max_arrows <= bp.max_arrows:
                failures.append(f"gain_arrow({val}) max_arrows={bp.max_arrows}->{ap.max_arrows}")
        elif op == "gain_gold":
            if val > 0 and ap.gold <= bp.gold:
                failures.append(f"gain_gold({val}) gold={bp.gold}->{ap.gold}")
        elif op == "osty_attack":
            if not (dmg_dealt > 0 or has_e_dmg_ev):
                failures.append(f"osty_attack enemy_dmg={dmg_dealt}")
        elif op == "apply_power_self":
            if param:
                pk = normalize_power_name(param)
                if val > 0 and after.player_power(pk) <= before.player_power(pk):
                    failures.append(f"apply_power_self({param},{val}) p.{pk}={before.player_power(pk)}->{after.player_power(pk)}")
                elif val < 0 and after.player_power(pk) >= before.player_power(pk):
                    failures.append(f"apply_power_self({param},{val}) p.{pk}={before.player_power(pk)}->{after.player_power(pk)}")
        elif op == "apply_power_target":
            if param:
                pk = normalize_power_name(param)
                e0_b = before.monsters[0].powers.get(pk, 0) if 0 in before.monsters else 0
                e0_a = after.monsters[0].powers.get(pk, 0) if 0 in after.monsters else 0
                if val > 0 and e0_a <= e0_b:
                    failures.append(f"apply_power_target({param},{val}) e0.{pk}={e0_b}->{e0_a}")
                elif val < 0 and e0_a >= e0_b:
                    failures.append(f"apply_power_target({param},{val}) e0.{pk}={e0_b}->{e0_a}")
        elif op == "apply_power_all":
            if param:
                pk = normalize_power_name(param)
                e0_b = before.monsters[0].powers.get(pk, 0) if 0 in before.monsters else 0
                e0_a = after.monsters[0].powers.get(pk, 0) if 0 in after.monsters else 0
                e1_b = before.monsters[1].powers.get(pk, 0) if 1 in before.monsters else 0
                e1_a = after.monsters[1].powers.get(pk, 0) if 1 in after.monsters else 0
                if val > 0 and not (e0_a > e0_b and e1_a > e1_b):
                    failures.append(f"apply_power_all({param},{val}) e0={e0_b}->{e0_a} e1={e1_b}->{e1_a}")
                elif val < 0 and not (e0_a < e0_b and e1_a < e1_b):
                    failures.append(f"apply_power_all({param},{val}) e0={e0_b}->{e0_a} e1={e1_b}->{e1_a}")
        elif op == "discard_random":
            # Player might pick or discard randomly; either hand decreased or discard increased
            pass
        elif op == "exhaust_random":
            pass
        elif op == "upgrade_hand":
            pass
        elif op == "scry_top":
            pass
        elif op == "enchant_card":
            pass

    return failures, notes


def run_card_case(sess: CaseSession, card: Dict[str, Any]) -> TestCaseResult:
    t0 = time.perf_counter()
    cid = card["id"]
    name = card.get("name", cid)
    ctype = card.get("type", "Skill")
    cls = card.get("cardClass", "Ironclad")
    hero_code = HERO_CODE_MAP.get(cls, "i")
    seed = f"CARD_{cid}"
    case_id = f"card:{cid}"

    def finish(status: CaseStatus, summary: str, expected: str = "", actual: str = "", details: Optional[Dict[str, Any]] = None) -> TestCaseResult:
        return TestCaseResult(
            case_id=case_id,
            suite="cards",
            entity_id=cid,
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

    # Setup clean combat arena (give enough energy for high-cost cards like midnight=12)
    want_energy = max(10, int(card.get("cost") or 0) + 2)
    setup_cmds = [
        f"n {hero_code} {seed}",
        "god rel clear",
        "god pot clear",
        "god arena jaw_worm@200 jaw_worm@200",
        "god intent 0 def 0 --lock",
        "god intent 1 def 0 --lock",
        "god hp 50 80",
        f"god e {want_energy}",
        "god stars 10",
        "god osty 20 20",
        "god orbslot 3",
        "god orb lightning 2",
        "god arrow 5 5",
        "god blk p 10",
        "god clear all",
        "god card strike_r 5 draw",
        "god card defend_r 3 discard",
        "god card strike_r 2 hand",
        "god card defend_r 1 hand",
    ]
    if cid in _SPECIAL_PRECONDITIONS:
        setup_cmds.extend(_SPECIAL_PRECONDITIONS[cid])
    elif cid == "radiate":
        setup_cmds.extend(["god card gleam 1 hand"])
    elif card.get("dislodge"):
        # Pre-impale 2 arrows on E0 so dislodge has targets
        setup_cmds.extend(["god card shot 1 hand" if False else "god arrow 5 5"])

    res = sess.run_many(setup_cmds)
    if res.crashed:
        return finish(CaseStatus.CRASH, f"Setup crashed: {res.err_lines}")
    if not res.ok or res.state is None:
        return finish(CaseStatus.FAIL, f"Setup failed: {res.err_lines}")

    # For radiate, play gleam first so starsGainedThisTurn > 0
    if cid == "radiate":
        gidx = res.state.hand_index_of("gleam")
        if gidx is not None:
            sess.run(f"p {gidx}")

    # For dislodge cards, try shooting one arrow card first if available (fallback ignore)
    if card.get("dislodge"):
        shoot_try = sess.run("god card quick_shot 1 hand")
        if shoot_try.ok and shoot_try.state:
            sidx = shoot_try.state.hand_index_of("quick_shot")
            if sidx is not None:
                sess.run(f"p {sidx} 0")
                sess.run("god e 10")

    # Add card under test
    add_res = sess.run(f"god card {cid} 1 hand")
    if add_res.crashed:
        return finish(CaseStatus.CRASH, f"god card crashed: {add_res.err_lines}")
    if not add_res.ok or add_res.state is None:
        return finish(CaseStatus.FAIL, f"god card failed: {add_res.err_lines}")

    before = add_res.state
    hidx = before.hand_index_of(cid)
    if hidx is None:
        return finish(CaseStatus.FAIL, f"Card {cid} not found in hand after god card")

    hand_card = next((c for c in before.hand if c.index == hidx), None)
    effs = card.get("effects") or []
    target = card.get("target", "Self")

    # 1. Multiplayer-only ally cards cannot meaningfully resolve solo
    if card.get("multiplayerOnly") and target in ("SingleAlly", "AllAllies"):
        return finish(CaseStatus.SKIP, f"multiplayer_only target={target}", details={"target": target})

    # 2. Curse / Status / Quest cards (cost < 0 or unplayable; cost >= 0 are playable in STS2!)
    card_cost = int(card.get("cost") or 0)
    if ctype in ("Curse", "Status", "Quest"):
        if card_cost >= 0:
            play_res = sess.run(f"p {hidx}")
            if play_res.crashed:
                return finish(CaseStatus.CRASH, f"Crash playing playable {ctype} {cid}: {play_res.err_lines}")
            if not play_res.ok or not play_res.state:
                return finish(CaseStatus.FAIL, f"Playable {ctype} {cid} (cost={card_cost}) failed: {play_res.err_lines}")
            after = play_res.state
            if card.get("exhaust") and after.exhaust_count < before.exhaust_count + 1:
                return finish(CaseStatus.FAIL, f"Playable exhaust {ctype} did not exhaust", "exhaust+1", f"{before.exhaust_count}->{after.exhaust_count}")
            return finish(CaseStatus.PASS, f"Playable {ctype} (cost={card_cost}) resolved cleanly")

        play_res = sess.run(f"p {hidx}")
        if play_res.crashed:
            return finish(CaseStatus.CRASH, f"Crash trying to play unplayable {ctype}: {play_res.err_lines}")
        if play_res.ok:
            return finish(CaseStatus.FAIL, f"Unplayable {ctype} card was allowed to be played!", "ERR", "OK")

        # End-of-turn checks for burn / ethereal / retain
        if cid == "burn" or card.get("ethereal") or card.get("retain"):
            eot = sess.run("e")
            if eot.crashed:
                return finish(CaseStatus.CRASH, f"Crash on EOT for {cid}: {eot.err_lines}")
            ea = eot.state
            if cid == "burn" and ea:
                # Player has 10 blk; burn deals 2 thorns damage ignoring block or blocked
                if any("dmg:P" in t for t in eot.ev_tokens) or ea.player.hp < before.player.hp:
                    return finish(CaseStatus.PASS, "Burn blocked play & dealt EOT damage")
                return finish(CaseStatus.FAIL, "Burn did not trigger EOT damage", "hp_loss=2", f"hp={before.player.hp}->{ea.player.hp}")
            if card.get("ethereal") and ea:
                if ea.exhaust_count > before.exhaust_count:
                    return finish(CaseStatus.PASS, f"Unplayable ethereal {ctype} blocked play & exhausted EOT")
                return finish(CaseStatus.FAIL, "Ethereal card did not exhaust EOT", f"exhaust>{before.exhaust_count}", f"{ea.exhaust_count}")
            if card.get("retain") and ea:
                if any(c.def_id == cid for c in ea.hand):
                    return finish(CaseStatus.PASS, f"Unplayable retain {ctype} stayed in hand EOT")
                return finish(CaseStatus.FAIL, "Retain card left hand EOT", "in hand", "not in hand")
        return finish(CaseStatus.PASS, f"Unplayable {ctype} correctly rejected")

    # 3. Playable Attack / Skill / Power cards
    play_cmd = f"p {hidx} 0" if (hand_card and hand_card.target == "E") else f"p {hidx}"
    sess.all_ev_tokens.clear()
    play_res = sess.run(play_cmd)
    if play_res.crashed:
        return finish(CaseStatus.CRASH, f"Crash playing {cid}: {play_res.err_lines}")
    if not play_res.ok:
        return finish(CaseStatus.FAIL, f"Failed to play {cid}: {play_res.err_lines}", "OK", "; ".join(play_res.err_lines))

    ev_collect = list(play_res.ev_tokens)
    pick_res = sess.auto_resolve_picks()
    if pick_res.crashed:
        return finish(CaseStatus.CRASH, f"Crash resolving pick for {cid}: {pick_res.err_lines}")
    ev_collect.extend(sess.all_ev_tokens)
    after = sess.last_state
    if after is None:
        return finish(CaseStatus.FAIL, "Missing state snapshot after play")

    # Hardcoded-only card check
    if not effs and cid in _HARDCODED_ONLY_EXPECT:
        fails = []
        notes = []
        for tok in _HARDCODED_ONLY_EXPECT[cid]:
            ok, note = _check_token(tok, before, after, ev_collect)
            notes.append(note)
            if not ok:
                fails.append(f"{tok} ({note})")
        if fails:
            return finish(CaseStatus.FAIL, "Hardcoded effect mismatch: " + "; ".join(fails),
                          str(_HARDCODED_ONLY_EXPECT[cid]), "; ".join(notes))
        return finish(CaseStatus.PASS, "Hardcoded OK: " + ", ".join(notes[:4]))

    # Playable card with NO JSON effects, NO hardcoded handler
    if not effs and cid not in _HARDCODED_ONLY_EXPECT:
        base_d = int(card.get("damage") or 0)
        base_b = int(card.get("block") or 0)
        dmg_dealt = before.total_enemy_hp() - after.total_enemy_hp()
        blk_gain = after.player.blk - before.player.blk
        if base_d > 0 or base_b > 0:
            if base_d > 0 and dmg_dealt <= 0:
                return finish(CaseStatus.FAIL, "Base damage not dealt", f"dmg>{0}", f"dmg={dmg_dealt}")
            if base_b > 0 and blk_gain <= 0:
                return finish(CaseStatus.FAIL, "Base block not gained", f"blk>{0}", f"blk={blk_gain}")
            return finish(CaseStatus.PASS, f"Base stat OK (dmg={dmg_dealt}, blk={blk_gain})")
        # Detect zero-effect no-op cards
        no_change = (
            dmg_dealt == 0
            and blk_gain == 0
            and after.player.hp == before.player.hp
            and after.player.stars == before.player.stars - int(card.get("starCost") or 0)
            and after.player.osty_hp == before.player.osty_hp
            and after.player.forge == before.player.forge
            and after.player.orb_count == before.player.orb_count
            and after.player_powers == before.player_powers
            and all(after.monsters[i].powers == before.monsters[i].powers for i in after.monsters if i in before.monsters)
            and not any(t.startswith(("dr:", "dmg:", "blk:", "pw:", "orb_", "shot:", "dislodge:", "pick=")) for t in ev_collect)
        )
        if no_change:
            return finish(CaseStatus.UNIMPLEMENTED, "No declarative effects, no hardcoded handler, and zero observable gameplay effect")
        return finish(CaseStatus.PASS, "Observed side effect despite missing effects array")

    # Declarative effects card
    fails, notes = _check_declarative_effects(card, before, after, ev_collect)
    # Check exhaust pile delta for exhaust cards (skip if combat ended)
    if card.get("exhaust") and after.phase == "CMB" and after.exhaust_count < before.exhaust_count + 1:
        # Some exhaust cards trigger reshuffle or are Power; only flag non-Power
        if ctype != "Power":
            fails.append(f"exhaust card did not increase exhaustPile ({before.exhaust_count}->{after.exhaust_count})")

    if fails:
        return finish(
            CaseStatus.FAIL,
            "; ".join(fails),
            expected=json.dumps([e.get("op") + (f":{e.get('param')}" if e.get("param") else "") for e in effs], ensure_ascii=False),
            actual=f"dmg={before.total_enemy_hp()-after.total_enemy_hp()},blk+={after.player.blk-before.player.blk},ev={ev_collect[:6]}",
        )
    return finish(CaseStatus.PASS, "OK: " + (", ".join(notes[:4]) if notes else f"{len(effs)} ops verified"))
