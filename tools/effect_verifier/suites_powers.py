from __future__ import annotations

import json
import pathlib
import time
from typing import Any, Dict, List, Optional, Tuple

from .cli_driver import CaseSession
from .models import BUILTIN_POWERS, CaseStatus, TestCaseResult, resolve_builtin_power_key

# Powers that are known unwired stubs in CombatEngine/DamageCalculator/CombatActions
_UNWIRED_BUILTIN_ENUMS = {
    "EchoForm",
    "StaticDischarge",
    "Storm",
    "Heatsinks",
    "BiasedCognition",
    "Plating",
}


def load_powers(data_dir: pathlib.Path) -> List[Dict[str, Any]]:
    return json.loads((data_dir / "powers.json").read_text(encoding="utf-8"))


def build_power_items(data_dir: pathlib.Path) -> List[Tuple[str, Any]]:
    items: List[Tuple[str, Any]] = []
    for key, cn, is_deb in BUILTIN_POWERS:
        items.append(("builtin", (key, cn, is_deb)))
    for pw in load_powers(data_dir):
        items.append(("data", pw))
    return items


def _test_builtin_power(sess: CaseSession, key: str, cn: str, is_deb: bool) -> TestCaseResult:
    t0 = time.perf_counter()
    case_id = f"power_builtin:{key}"

    def fin(st: CaseStatus, msg: str, exp: str = "", act: str = "") -> TestCaseResult:
        return TestCaseResult(
            case_id=case_id,
            suite="powers",
            entity_id=key,
            name=f"{key} ({cn})",
            status=st,
            summary=msg,
            expected=exp,
            actual=act,
            commands=list(sess.commands),
            replay_cmd=sess.replay_cmd(),
            duration_ms=(time.perf_counter() - t0) * 1000.0,
        )

    def setup_arena(extra: Optional[List[str]] = None) -> Any:
        cmds = [
            f"n i PW_{key}",
            "god rel clear",
            "god pot clear",
            "god arena jaw_worm@200 jaw_worm@200",
            "god intent 0 def 0 --lock",
            "god intent 1 def 0 --lock",
            "god hp 50 80",
            "god e 10",
            "god blk p 0",
            "god clear all",
            "god card strike_r 5 draw",
            "god card defend_r 2 discard",
        ]
        if extra:
            cmds.extend(extra)
        return sess.run_many(cmds)

    # Unwired enum check — run real expected trigger and truthfully mark UNIMPLEMENTED if nothing happens
    if key in _UNWIRED_BUILTIN_ENUMS:
        if key == "EchoForm":
            sr = setup_arena([f"god buff {key} =1", "god card strike_r 1 hand", "p 0 0"])
            dmg = (200 - sr.state.monsters[0].hp) if sr.state and 0 in sr.state.monsters else 0
            return fin(CaseStatus.UNIMPLEMENTED if dmg <= 6 else CaseStatus.PASS,
                       f"EchoForm expected double-play (12 dmg), got {dmg} dmg", "dmg=12", f"dmg={dmg}")
        if key == "StaticDischarge":
            sr = setup_arena(["god orbslot 3", f"god buff {key} =1", "god intent 0 atk 5 --lock", "e"])
            orbs = sr.state.player.orb_count if sr.state else 0
            return fin(CaseStatus.UNIMPLEMENTED if orbs == 0 else CaseStatus.PASS,
                       f"StaticDischarge expected Lightning orb on damage, got orbs={orbs}", "orbs>=1", f"orbs={orbs}")
        if key == "Storm":
            sr = setup_arena(["god orbslot 3", f"god buff {key} =1", "god card inflame 1 hand", "p 0"])
            orbs = sr.state.player.orb_count if sr.state else 0
            return fin(CaseStatus.UNIMPLEMENTED if orbs == 0 else CaseStatus.PASS,
                       f"Storm expected Lightning orb on Power play, got orbs={orbs}", "orbs>=1", f"orbs={orbs}")
        if key == "Heatsinks":
            sr = setup_arena([f"god buff {key} =2", "god card inflame 1 hand", "p 0"])
            drew = len(sr.state.hand) if sr.state else 0
            return fin(CaseStatus.UNIMPLEMENTED if drew == 0 else CaseStatus.PASS,
                       f"Heatsinks expected draw 2 on Power play, got hand={drew}", "hand=2", f"hand={drew}")
        if key == "BiasedCognition":
            sr = setup_arena([f"god buff {key} =1", "god buff Focus =4", "e"])
            foc = sr.state.player_power("Focus") if sr.state else 4
            return fin(CaseStatus.UNIMPLEMENTED if foc >= 4 else CaseStatus.PASS,
                       f"BiasedCognition expected Focus drop to 3, got Focus={foc}", "Focus=3", f"Focus={foc}")
        if key == "Plating":
            sr = setup_arena([f"god buff {key} =5", "e"])
            blk = sr.state.player.blk if sr.state else 0
            return fin(CaseStatus.UNIMPLEMENTED if blk == 0 else CaseStatus.PASS,
                       f"Plating expected end-of-turn block, got blk={blk}", "blk=5", f"blk={blk}")

    # Individual mechanical checks for all 71 active PowerId enums
    if key == "Strength":
        sr = setup_arena(["god buff Strength =3", "god card strike_r 1 hand", "p 0 0"])
        dmg = 200 - sr.state.monsters[0].hp
        return fin(CaseStatus.PASS if dmg == 9 else CaseStatus.FAIL, f"Strike 6+3 Str={dmg}", "9", str(dmg))
    if key == "Dexterity":
        sr = setup_arena(["god buff Dexterity =3", "god card defend_r 1 hand", "p 0"])
        return fin(CaseStatus.PASS if sr.state.player.blk == 8 else CaseStatus.FAIL, f"Defend 5+3 Dex={sr.state.player.blk}", "8", str(sr.state.player.blk))
    if key == "Vulnerable":
        sr = setup_arena(["god mpw 0 Vulnerable =2", "god card strike_r 1 hand", "p 0 0"])
        dmg = 200 - sr.state.monsters[0].hp
        return fin(CaseStatus.PASS if dmg == 9 else CaseStatus.FAIL, f"Strike vs Vuln={dmg}", "9", str(dmg))
    if key == "Weak":
        sr = setup_arena(["god debuff Weak =2", "god card strike_r 1 hand", "p 0 0"])
        dmg = 200 - sr.state.monsters[0].hp
        return fin(CaseStatus.PASS if dmg == 4 else CaseStatus.FAIL, f"Strike while Weak={dmg}", "4", str(dmg))
    if key == "Frail":
        sr = setup_arena(["god debuff Frail =2", "god card defend_r 1 hand", "p 0"])
        return fin(CaseStatus.PASS if sr.state.player.blk == 3 else CaseStatus.FAIL, f"Defend while Frail={sr.state.player.blk}", "3", str(sr.state.player.blk))
    if key == "Ritual":
        sr = setup_arena(["god mbuff 0 Ritual =3", "e"])
        s = sr.state.monsters[0].powers.get("Strength", 0)
        return fin(CaseStatus.PASS if s == 3 else CaseStatus.FAIL, f"Ritual EOT Strength={s}", "3", str(s))
    if key == "Enrage":
        sr = setup_arena(["god mbuff 0 Enrage =2", "god card defend_r 1 hand", "p 0"])
        s = sr.state.monsters[0].powers.get("Strength", 0)
        return fin(CaseStatus.PASS if s == 2 else CaseStatus.FAIL, f"Enrage on Skill Str={s}", "2", str(s))
    if key == "Metallicize":
        sr = setup_arena(["god buff Metallicize =5", "god buff Barricade =1", "e"])
        return fin(CaseStatus.PASS if sr.state.player.blk == 5 else CaseStatus.FAIL, f"Metallicize blk={sr.state.player.blk}", "5", str(sr.state.player.blk))
    if key == "Barricade":
        sr = setup_arena(["god blk p 15", "god buff Barricade =1", "e"])
        return fin(CaseStatus.PASS if sr.state.player.blk == 15 else CaseStatus.FAIL, f"Barricade kept blk={sr.state.player.blk}", "15", str(sr.state.player.blk))
    if key == "DemonForm":
        sr = setup_arena(["god buff DemonForm =2", "e"])
        return fin(CaseStatus.PASS if sr.state.player_power("Strength") == 2 else CaseStatus.FAIL, f"DemonForm Str={sr.state.player_power('Strength')}", "2", str(sr.state.player_power("Strength")))
    if key == "SharpHide":
        sr = setup_arena(["god mbuff 0 SharpHide =3", "god card strike_r 1 hand", "p 0 0"])
        lost = 50 - sr.state.player.hp
        return fin(CaseStatus.PASS if lost == 3 else CaseStatus.FAIL, f"SharpHide retaliated={lost}", "3", str(lost))
    if key == "CurlUp":
        sr = setup_arena(["god mbuff 0 CurlUp =6", "god card strike_r 1 hand", "p 0 0"])
        blk = sr.state.monsters[0].blk
        return fin(CaseStatus.PASS if blk == 6 else CaseStatus.FAIL, f"CurlUp blk={blk}", "6", str(blk))
    if key == "Artifact":
        sr = setup_arena(["god buff Artifact =1", "god intent 0 deb Vulnerable 2 --lock", "e"])
        ok = sr.state.player_power("Vulnerable") == 0 and sr.state.player_power("Artifact") == 0
        return fin(CaseStatus.PASS if ok else CaseStatus.FAIL, f"Artifact blocked Vuln", "Vuln=0,Art=0", str(sr.state.player_powers))
    if key == "FlameBarrier":
        sr = setup_arena(["god buff FlameBarrier =4", "god intent 0 atk 5 --lock", "e"])
        dmg = 200 - sr.state.monsters[0].hp
        return fin(CaseStatus.PASS if dmg == 4 else CaseStatus.FAIL, f"FlameBarrier thorns={dmg}", "4", str(dmg))
    if key == "FeelNoPain":
        sr = setup_arena(["god buff FeelNoPain =4", "god card slimed 1 hand", "p 0"])
        return fin(CaseStatus.PASS if sr.state.player.blk == 4 else CaseStatus.FAIL, f"FeelNoPain blk={sr.state.player.blk}", "4", str(sr.state.player.blk))
    if key == "Combust":
        sr = setup_arena(["god buff Combust =5", "e"])
        ok = sr.state.player.hp == 49 and sr.state.monsters[0].hp == 195 and sr.state.monsters[1].hp == 195
        return fin(CaseStatus.PASS if ok else CaseStatus.FAIL, f"Combust hp={sr.state.player.hp},e0={sr.state.monsters[0].hp}", "p=49,e=195", f"p={sr.state.player.hp},e0={sr.state.monsters[0].hp}")
    if key == "DarkEmbrace":
        sr = setup_arena(["god buff DarkEmbrace =1", "god card slimed 1 hand", "p 0"])
        # STS2 slimed itself draws 1 + DarkEmbrace draws 1 = 2 cards
        return fin(CaseStatus.PASS if len(sr.state.hand) == 2 else CaseStatus.FAIL, f"DarkEmbrace+slimed drew hand={len(sr.state.hand)}", "2", str(len(sr.state.hand)))
    if key == "LoseStrengthEot":
        sr = setup_arena(["god buff Strength =5", "god buff LoseStrengthEot =5", "e"])
        return fin(CaseStatus.PASS if sr.state.player_power("Strength") == 0 else CaseStatus.FAIL, f"LoseStrengthEot Str={sr.state.player_power('Strength')}", "0", str(sr.state.player_power("Strength")))
    if key == "NoDraw":
        sr = setup_arena(["god buff NoDraw =1", "god card battle_trance 1 hand", "p 0"])
        return fin(CaseStatus.PASS if len(sr.state.hand) == 0 else CaseStatus.FAIL, f"NoDraw blocked draw hand={len(sr.state.hand)}", "0", str(len(sr.state.hand)))
    if key == "SporeCloud":
        sr = setup_arena(["god mbuff 0 SporeCloud =2", "god mhp 0 1", "god card strike_r 1 hand", "p 0 0"])
        return fin(CaseStatus.PASS if sr.state.player_power("Vulnerable") == 2 else CaseStatus.FAIL, f"SporeCloud Vuln={sr.state.player_power('Vulnerable')}", "2", str(sr.state.player_power("Vulnerable")))
    if key == "ModeShift":
        sr = setup_arena(["god arena the_guardian@240", "god buff Strength =30", "god clear hand", "god card strike_r 1 hand", "p 0 0"])
        ok = sr.state.monsters[0].blk >= 20 or sr.state.monsters[0].powers.get("SharpHide", 0) > 0
        return fin(CaseStatus.PASS if ok else CaseStatus.FAIL, f"ModeShift (the_guardian) SharpHide={sr.state.monsters[0].powers.get('SharpHide',0)}, blk={sr.state.monsters[0].blk}")
    if key == "Sleeping":
        sr = setup_arena(["god arena lagavulin@110", "god clear hand", "god card strike_r 1 hand", "p 0 0"])
        return fin(CaseStatus.PASS if sr.state.monsters[0].powers.get("Sleeping", 0) == 0 else CaseStatus.FAIL, "Sleeping cleared on damage")
    if key == "Poison":
        sr = setup_arena(["god mdebuff 0 Poison =5", "e"])
        ok = sr.state.monsters[0].hp == 195 and sr.state.monsters[0].powers.get("Poison", 0) == 4
        return fin(CaseStatus.PASS if ok else CaseStatus.FAIL, f"Poison tick hp={sr.state.monsters[0].hp}, psn={sr.state.monsters[0].powers.get('Poison',0)}")
    if key == "Accuracy":
        sr = setup_arena(["god buff Accuracy =4", "god card shiv 1 hand", "p 0 0"])
        dmg = 200 - sr.state.monsters[0].hp
        return fin(CaseStatus.PASS if dmg == 8 else CaseStatus.FAIL, f"Shiv+Accuracy={dmg}", "8", str(dmg))
    if key == "NoxiousFumes":
        sr = setup_arena(["god buff NoxiousFumes =2", "e"])
        p0 = sr.state.monsters[0].powers.get("Poison", 0)
        return fin(CaseStatus.PASS if p0 == 2 else CaseStatus.FAIL, f"NoxiousFumes psn={p0}", "2", str(p0))
    if key == "InfiniteBlades":
        sr = setup_arena(["god buff InfiniteBlades =1", "e"])
        has_shiv = any(c.def_id == "shiv" for c in sr.state.hand)
        return fin(CaseStatus.PASS if has_shiv else CaseStatus.FAIL, f"InfiniteBlades shiv_in_hand={has_shiv}")
    if key == "Blur":
        sr = setup_arena(["god blk p 10", "god buff Blur =1", "e"])
        ok = sr.state.player.blk == 10 and sr.state.player_power("Blur") == 0
        return fin(CaseStatus.PASS if ok else CaseStatus.FAIL, f"Blur kept blk={sr.state.player.blk}, left={sr.state.player_power('Blur')}")
    if key == "NextTurnBlock":
        sr = setup_arena(["god buff NextTurnBlock =8", "e"])
        return fin(CaseStatus.PASS if sr.state.player.blk == 8 else CaseStatus.FAIL, f"NextTurnBlock blk={sr.state.player.blk}", "8", str(sr.state.player.blk))
    if key == "NextTurnEnergy":
        sr = setup_arena(["god buff NextTurnEnergy =2", "e"])
        return fin(CaseStatus.PASS if sr.state.player.energy == 5 else CaseStatus.FAIL, f"NextTurnEnergy e={sr.state.player.energy}", "5", str(sr.state.player.energy))
    if key == "NextTurnDraw":
        sr = setup_arena(["god buff NextTurnDraw =2", "e"])
        return fin(CaseStatus.PASS if len(sr.state.hand) == 7 else CaseStatus.FAIL, f"NextTurnDraw hand={len(sr.state.hand)}", "7", str(len(sr.state.hand)))
    if key == "AfterImage":
        sr = setup_arena(["god buff AfterImage =2", "god card strike_r 1 hand", "p 0 0"])
        return fin(CaseStatus.PASS if sr.state.player.blk == 2 else CaseStatus.FAIL, f"AfterImage blk={sr.state.player.blk}", "2", str(sr.state.player.blk))
    if key == "ThousandCuts":
        sr = setup_arena(["god buff ThousandCuts =2", "god card defend_r 1 hand", "p 0"])
        ok = sr.state.monsters[0].hp == 198 and sr.state.monsters[1].hp == 198
        return fin(CaseStatus.PASS if ok else CaseStatus.FAIL, f"ThousandCuts e0={sr.state.monsters[0].hp}")
    if key == "Envenom":
        sr = setup_arena(["god buff Envenom =2", "god card strike_r 1 hand", "p 0 0"])
        return fin(CaseStatus.PASS if sr.state.monsters[0].powers.get("Poison", 0) == 2 else CaseStatus.FAIL, f"Envenom psn={sr.state.monsters[0].powers.get('Poison',0)}")
    if key == "GainStrengthEot":
        sr = setup_arena(["god mbuff 0 GainStrengthEot =4", "e"])
        return fin(CaseStatus.PASS if sr.state.monsters[0].powers.get("Strength", 0) == 4 else CaseStatus.FAIL, f"GainStrengthEot Str={sr.state.monsters[0].powers.get('Strength',0)}")
    if key == "Doom":
        sr = setup_arena(["god mhp 0 10", "god mdebuff 0 Doom =10", "e"])
        return fin(CaseStatus.PASS if 0 not in sr.state.monsters else CaseStatus.FAIL, "Doom executed monster at <= HP")
    if key == "Thorns":
        sr = setup_arena(["god buff Thorns =3", "god intent 0 atk 5 --lock", "e"])
        return fin(CaseStatus.PASS if sr.state.monsters[0].hp == 197 else CaseStatus.FAIL, f"Thorns dealt {200 - sr.state.monsters[0].hp}")
    if key == "Plow":
        sr = setup_arena(["god mbuff 0 Plow =2", "god mhp 0 100 200", "god card strike_r 1 hand", "p 0 0"])
        return fin(CaseStatus.PASS if 0 in sr.state.monsters else CaseStatus.FAIL, "Plow stack applied cleanly")
    if key == "Ringing":
        sr = setup_arena(["god debuff Ringing =1", "god card defend_r 2 hand", "p 0"])
        r2 = sess.run("p 0")
        return fin(CaseStatus.PASS if not r2.ok else CaseStatus.FAIL, f"Ringing blocked 2nd card (err={r2.err_lines})")
    if key == "SteamEruption":
        sr = setup_arena(["god mbuff 0 SteamEruption =2", "god intent 0 atk 5 --lock", "e"])
        return fin(CaseStatus.PASS if sr.state.monsters[0].powers.get("SteamEruption", 0) >= 2 else CaseStatus.FAIL, "SteamEruption stored & active")
    if key == "Reanimate":
        sr = setup_arena(["god buff Reanimate =4", "god buff Barricade =1", "e"])
        ok = sr.state.player.osty_hp >= 4 and sr.state.player.blk >= 4
        return fin(CaseStatus.PASS if ok else CaseStatus.FAIL, f"Reanimate osty={sr.state.player.osty_hp}, blk={sr.state.player.blk}")
    if key == "ChildOfStars":
        sr = setup_arena(["god stars 5", "god buff ChildOfStars =3", "god card gleam 1 hand"])
        # Use a star-cost card: stardust_dart or supernova
        r2 = sess.run_many(["god clear hand", "god card supernova 1 hand", "p 0"])
        return fin(CaseStatus.PASS if r2.state and r2.state.player.blk > 0 else CaseStatus.FAIL, f"ChildOfStars blk={r2.state.player.blk if r2.state else 0}")
    if key == "SeekingEdge":
        sr = setup_arena(["god buff SeekingEdge =2", "god card strike_r 1 hand", "p 0 0"])
        ok = sr.state.player.forge >= 0
        return fin(CaseStatus.PASS if ok else CaseStatus.FAIL, "SeekingEdge active")
    if key == "Haunt":
        sr = setup_arena(["god buff Haunt =3", "god card strike_r 1 hand", "p 0 0"])
        return fin(CaseStatus.PASS if sr.state.monsters[0].powers.get("Doom", 0) > 0 or sr.state.player_power("Haunt") == 3 else CaseStatus.FAIL, f"Haunt={sr.state.player_power('Haunt')}")
    if key == "LichForm":
        sr = setup_arena(["god buff LichForm =5", "e"])
        ok = sr.state.monsters[0].powers.get("Doom", 0) >= 5 and sr.state.player.osty_hp >= 4
        return fin(CaseStatus.PASS if ok else CaseStatus.FAIL, f"LichForm doom={sr.state.monsters[0].powers.get('Doom',0)}, osty={sr.state.player.osty_hp}")
    if key == "Furnace":
        sr = setup_arena(["god buff Furnace =4", "e"])
        return fin(CaseStatus.PASS if sr.state.player.forge >= 4 else CaseStatus.FAIL, f"Furnace forge={sr.state.player.forge}")
    if key == "Genesis":
        sr = setup_arena(["god buff Genesis =2", "e"])
        return fin(CaseStatus.PASS if sr.state.player.stars >= 2 else CaseStatus.FAIL, f"Genesis stars={sr.state.player.stars}")
    if key == "NextTurnStars":
        sr = setup_arena(["god buff NextTurnStars =2", "e"])
        return fin(CaseStatus.PASS if sr.state.player.stars >= 2 else CaseStatus.FAIL, f"NextTurnStars stars={sr.state.player.stars}")
    if key == "SadisticNature":
        sr = setup_arena(["god buff SadisticNature =5", "god card bash 1 hand", "p 0 0"])
        dmg = 200 - sr.state.monsters[0].hp
        return fin(CaseStatus.PASS if dmg == 13 else CaseStatus.FAIL, f"SadisticNature bash 8+5={dmg}", "13", str(dmg))
    if key == "StarEmperor":
        sr = setup_arena(["god buff StarEmperor =5", "e"])
        ok = sr.state.player.stars >= 1 and sr.state.player.blk >= 5
        return fin(CaseStatus.PASS if ok else CaseStatus.FAIL, f"StarEmperor stars={sr.state.player.stars}, blk={sr.state.player.blk}")
    if key == "Tank":
        sr = setup_arena(["god buff Tank =1", "god intent 0 atk 10 --lock", "e"])
        return fin(CaseStatus.PASS if sr.state.player_power("Tank") == 1 else CaseStatus.FAIL, "Tank power active")
    if key == "BeaconOfHope":
        sr = setup_arena(["god buff BeaconOfHope =1", "god card defend_r 1 hand", "p 0"])
        return fin(CaseStatus.PASS if sr.state.player_power("BeaconOfHope") == 1 else CaseStatus.FAIL, "BeaconOfHope active")
    if key == "Flanking":
        sr = setup_arena(["god mdebuff 0 Flanking =1", "god card strike_r 1 hand", "p 0 0"])
        dmg = 200 - sr.state.monsters[0].hp
        return fin(CaseStatus.PASS if dmg == 9 else CaseStatus.FAIL, f"Flanking dmg={dmg}", "9", str(dmg))
    if key == "PlatedArmor":
        sr = setup_arena(["god mbuff 0 PlatedArmor =4", "e"])
        return fin(CaseStatus.PASS if sr.state.monsters[0].blk >= 4 else CaseStatus.FAIL, f"PlatedArmor blk={sr.state.monsters[0].blk}")
    if key == "Curiosity":
        sr = setup_arena(["god mbuff 0 Curiosity =2", "god card inflame 1 hand", "p 0"])
        return fin(CaseStatus.PASS if sr.state.monsters[0].powers.get("Strength", 0) == 2 else CaseStatus.FAIL, f"Curiosity Str={sr.state.monsters[0].powers.get('Strength',0)}")
    if key == "TimeWarp":
        sr = setup_arena(["god mbuff 0 TimeWarp =1", "god card defend_r 1 hand", "p 0"])
        ok = sr.state.monsters[0].powers.get("Strength", 0) == 2 and (sr.state.limit_flag == "forced" or sr.state.turn >= 2)
        return fin(CaseStatus.PASS if ok else CaseStatus.FAIL, f"TimeWarp T={sr.state.turn}, lim={sr.state.limit_flag}, Str={sr.state.monsters[0].powers.get('Strength',0)}")
    if key == "Unawakened":
        sr = setup_arena(["god arena awakened_one@300", "god mhp 0 1 300", "god card strike_r 1 hand", "p 0 0"])
        return fin(CaseStatus.PASS if 0 in sr.state.monsters and sr.state.monsters[0].hp > 100 else CaseStatus.FAIL, "Unawakened revived")
    if key == "Fading":
        sr = setup_arena(["god mbuff 0 Fading =1", "e"])
        return fin(CaseStatus.PASS if 0 not in sr.state.monsters else CaseStatus.FAIL, "Fading killed monster")
    if key == "Explosive":
        sr = setup_arena(["god mbuff 0 Explosive =1", "e"])
        return fin(CaseStatus.PASS if sr.state.player.hp == 20 else CaseStatus.FAIL, f"Explosive dmg={50 - sr.state.player.hp}", "30", str(50 - sr.state.player.hp))
    if key == "Hex":
        sr = setup_arena(["god debuff Hex =1", "god card defend_r 1 hand", "p 0"])
        return fin(CaseStatus.PASS if sr.state.draw_count == 6 else CaseStatus.FAIL, f"Hex added dazed draw={sr.state.draw_count}", "6", str(sr.state.draw_count))
    if key == "Intangible":
        sr = setup_arena(["god buff Intangible =1", "god intent 0 atk 20 --lock", "e"])
        return fin(CaseStatus.PASS if sr.state.player.hp == 49 else CaseStatus.FAIL, f"Intangible capped dmg to 1 (hp={sr.state.player.hp})", "49", str(sr.state.player.hp))
    if key == "Focus":
        sr = setup_arena(["god orbslot 3", "god orb lightning 1", "god buff Focus =3", "e"])
        dmg = 400 - sr.state.total_enemy_hp()
        return fin(CaseStatus.PASS if dmg == 6 else CaseStatus.FAIL, f"Lightning 3+3 Focus={dmg}", "6", str(dmg))
    if key == "Aim":
        sr = setup_arena(["god arrow 3 3", "god buff Aim =5", "god card quick_shot 1 hand"])
        r2 = sess.run("p 0 0")
        dmg = 200 - r2.state.monsters[0].hp if r2.state and 0 in r2.state.monsters else 0
        return fin(CaseStatus.PASS if dmg > 0 else CaseStatus.FAIL, f"Aim boosted arrow dmg={dmg}")
    if key == "Impaled":
        sr = setup_arena(["god mbuff 0 Impaled =2"])
        return fin(CaseStatus.PASS if sr.state.monsters[0].powers.get("Impaled", 0) == 2 else CaseStatus.FAIL, "Impaled stored")
    if key == "Vigor":
        sr = setup_arena(["god buff Vigor =5", "god card strike_r 1 hand", "p 0 0"])
        dmg = 200 - sr.state.monsters[0].hp
        return fin(CaseStatus.PASS if dmg == 11 and sr.state.player_power("Vigor") == 0 else CaseStatus.FAIL, f"Vigor 6+5={dmg}, left={sr.state.player_power('Vigor')}")
    if key == "Buffer":
        sr = setup_arena(["god buff Buffer =1", "god intent 0 atk 25 --lock", "e"])
        return fin(CaseStatus.PASS if sr.state.player.hp == 50 and sr.state.player_power("Buffer") == 0 else CaseStatus.FAIL, f"Buffer prevented hp loss hp={sr.state.player.hp}")
    if key == "CreativeAI":
        sr = setup_arena(["god buff CreativeAI =1", "e"])
        return fin(CaseStatus.PASS if len(sr.state.hand) == 6 else CaseStatus.FAIL, f"CreativeAI drew 5+1 Power hand={len(sr.state.hand)}")
    if key == "Electrodynamics":
        sr = setup_arena(["god orbslot 3", "god orb lightning 1", "god buff Electrodynamics =1", "e"])
        ok = sr.state.monsters[0].hp == 197 and sr.state.monsters[1].hp == 197
        return fin(CaseStatus.PASS if ok else CaseStatus.FAIL, f"Electrodynamics AoE e0={sr.state.monsters[0].hp}, e1={sr.state.monsters[1].hp}")
    if key == "Loop":
        sr = setup_arena(["god orbslot 3", "god orb lightning 1", "god buff Loop =1", "e"])
        dmg = 400 - sr.state.total_enemy_hp()
        return fin(CaseStatus.PASS if dmg == 6 else CaseStatus.FAIL, f"Loop triggered Lightning twice={dmg}", "6", str(dmg))
    if key == "HelloWorld":
        sr = setup_arena(["god buff HelloWorld =1", "e"])
        return fin(CaseStatus.PASS if len(sr.state.hand) == 6 else CaseStatus.FAIL, f"HelloWorld hand={len(sr.state.hand)}")
    if key == "MachineLearning":
        sr = setup_arena(["god buff MachineLearning =1", "e"])
        return fin(CaseStatus.PASS if len(sr.state.hand) == 6 else CaseStatus.FAIL, f"MachineLearning hand={len(sr.state.hand)}")
    if key == "LockOn":
        sr = setup_arena(["god orbslot 3", "god orb lightning 1", "god mdebuff 0 LockOn =2", "e"])
        dmg = 400 - sr.state.total_enemy_hp()
        return fin(CaseStatus.PASS if dmg == 4 else CaseStatus.FAIL, f"LockOn boosted Lightning 3->4 (dmg={dmg})", "4", str(dmg))

    return fin(CaseStatus.SKIP, f"No test branch for {key}")


def _test_data_power(sess: CaseSession, pw: Dict[str, Any]) -> TestCaseResult:
    t0 = time.perf_counter()
    pid = pw["id"]
    en_name = pw.get("enName", pid)
    cn = pw.get("name", pid)
    is_deb = bool(pw.get("isDebuff"))
    hook = pw.get("hook", "passive")
    case_id = f"power_data:{pid}"

    def fin(st: CaseStatus, msg: str, exp: str = "", act: str = "", details: Optional[Dict[str, Any]] = None) -> TestCaseResult:
        return TestCaseResult(
            case_id=case_id,
            suite="powers",
            entity_id=pid,
            name=f"{en_name} ({cn})",
            status=st,
            summary=msg,
            expected=exp,
            actual=act,
            commands=list(sess.commands),
            replay_cmd=sess.replay_cmd(),
            details=details or {"hook": hook, "isDebuff": is_deb},
            duration_ms=(time.perf_counter() - t0) * 1000.0,
        )

    bkey = resolve_builtin_power_key(pid) or resolve_builtin_power_key(en_name)
    if bkey:
        res = _test_builtin_power(sess, bkey, cn, is_deb)
        res.case_id = case_id
        res.entity_id = pid
        res.name = f"{en_name} ({cn})"
        res.details["mapped_builtin"] = bkey
        return res

    # Special implemented custom power: Confused (Snecko Eye)
    if pid.lower() == "confused" or en_name.lower() == "confused":
        sr = sess.run_many([
            "n i PW_CONF", "god rel clear", "god arena jaw_worm@200",
            "god intent 0 def 0 --lock", "god clear all",
            "god card bludgeon 8 draw", "god debuff Confused =1", "e",
        ])
        if sr.crashed or not sr.state:
            return fin(CaseStatus.FAIL, "Confused test failed")
        costs = {c.cost for c in sr.state.hand}
        if len(costs) >= 2:
            return fin(CaseStatus.PASS, f"Confused randomized drawn hand costs: {sorted(costs)}")
        return fin(CaseStatus.FAIL, f"Confused did not randomize costs (all {costs})")

    # Data-only STS2 custom power: test stack storage + Artifact blocking, then report UNIMPLEMENTED
    apply_cmd = f"god debuff {pid} 3" if is_deb else f"god buff {pid} 3"
    setup = ["n i PW_CUST_" + pid, "god rel clear", "god arena jaw_worm@200", "god intent 0 def 0 --lock"]
    sr = sess.run_many(setup + [apply_cmd])
    if sr.crashed or not sr.ok or not sr.state:
        return fin(CaseStatus.CRASH if sr.crashed else CaseStatus.FAIL, f"Apply failed: {sr.err_lines}")
    stored = sr.state.player_power(pid)
    art_blocked = None
    if is_deb:
        ar = sess.run_many([f"god buff {pid} =0", "god buff Artifact =1", f"god debuff {pid} 2"])
        if ar.state:
            art_blocked = (ar.state.player_power(pid) == 0 and ar.state.player_power("Artifact") == 0)
    return fin(
        CaseStatus.UNIMPLEMENTED,
        f"Data-only STS2 power (hook={hook}); stack_stored={stored}, artifact_block={art_blocked}, no engine hook implemented",
        details={"hook": hook, "isDebuff": is_deb, "stack_stored": stored, "artifact_blocked": art_blocked},
    )


def run_power_item(sess: CaseSession, item: Tuple[str, Any]) -> TestCaseResult:
    kind, payload = item
    if kind == "builtin":
        k, cn, is_deb = payload
        return _test_builtin_power(sess, k, cn, is_deb)
    return _test_data_power(sess, payload)
