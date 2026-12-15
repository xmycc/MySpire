param(
    [string]$ProjectRoot = "e:\testspire2"
)

[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
Add-Type -AssemblyName System.Drawing

$cacheDir = Join-Path $ProjectRoot "build-win32\sts_art_cache"
$imgRoot  = Join-Path $ProjectRoot "Resources\images"
foreach ($sub in @("cards", "events", "sprites", "relics", "potions", "map", "powers", "intents")) {
    New-Item -ItemType Directory -Force -Path (Join-Path $imgRoot $sub) | Out-Null
}
New-Item -ItemType Directory -Force -Path $cacheDir | Out-Null

$apiBase = "https://slay-the-spire.fandom.com/api.php"

function Resolve-WikiImageUrls {
    param([string[]]$FileTitles)
    $result = @{}
    for ($i = 0; $i -lt $FileTitles.Count; $i += 40) {
        $batch = $FileTitles[$i..([Math]::Min($i + 39, $FileTitles.Count - 1))]
        $joined = ($batch | ForEach-Object { [Uri]::EscapeDataString("File:$_") }) -join "|"
        $uri = "${apiBase}?action=query&titles=${joined}&prop=imageinfo&iiprop=url|size&format=json"
        $resp = Invoke-RestMethod -Uri $uri -TimeoutSec 20
        $normMap = @{}
        if ($resp.query.normalized) {
            foreach ($n in $resp.query.normalized) {
                $normMap[$n.to] = $n.from
            }
        }
        foreach ($prop in $resp.query.pages.PSObject.Properties) {
            $page = $prop.Value
            if ($page.imageinfo -and $page.imageinfo.Count -gt 0) {
                $t = $page.title
                $origTitle = if ($normMap.ContainsKey($t)) { $normMap[$t] } else { $t }
                $cleanKey = $origTitle -replace '^File:', ''
                $url = $page.imageinfo[0].url
                if ($url -notmatch 'format=original') {
                    if ($url -match '\?') { $url += "&format=original" } else { $url += "?format=original" }
                }
                $result[$cleanKey] = $url
                $result[($t -replace '^File:', '')] = $url
            }
        }
    }
    return $result
}

function Search-WikiImageFallback {
    param([string]$Prefix, [string]$PageTitle)
    if ($PageTitle) {
        try {
            $uri = "${apiBase}?action=query&titles=$([Uri]::EscapeDataString($PageTitle))&prop=pageimages&piprop=original&format=json"
            $resp = Invoke-RestMethod -Uri $uri -TimeoutSec 15
            foreach ($prop in $resp.query.pages.PSObject.Properties) {
                if ($prop.Value.original -and $prop.Value.original.source) {
                    $u = $prop.Value.original.source
                    if ($u -notmatch 'format=original') {
                        if ($u -match '\?') { $u += "&format=original" } else { $u += "?format=original" }
                    }
                    return $u
                }
            }
        } catch {}
    }
    if ($Prefix) {
        try {
            $uri = "${apiBase}?action=query&list=allimages&aiprefix=$([Uri]::EscapeDataString($Prefix))&ailimit=8&prop=url&format=json"
            $resp = Invoke-RestMethod -Uri $uri -TimeoutSec 15
            $cand = $resp.query.allimages | Where-Object { $_.name -notmatch 'Beta|Plus|Icon|Achievement' } | Select-Object -First 1
            if ($cand -and $cand.url) {
                $u = $cand.url
                if ($u -notmatch 'format=original') {
                    if ($u -match '\?') { $u += "&format=original" } else { $u += "?format=original" }
                }
                return $u
            }
        } catch {}
    }
    return $null
}

function Download-CachedFile {
    param([string]$Url, [string]$LocalName)
    $path = Join-Path $cacheDir $LocalName
    if (-not (Test-Path $path) -or (Get-Item $path).Length -lt 100) {
        Invoke-WebRequest -Uri $Url -OutFile $path -UseBasicParsing -TimeoutSec 25
    }
    return $path
}

function Save-CardPortraitCrop {
    param([string]$SrcPath, [string]$DestPath, [string]$CardType)
    $src = [System.Drawing.Bitmap]::FromFile($SrcPath)
    try {
        $sx = $src.Width / 678.0
        $sy = $src.Height / 874.0
        if ($CardType -eq "Attack") {
            $rx = [int](126 * $sx); $ry = [int](174 * $sy); $rw = [int](426 * $sx); $rh = [int](202 * $sy)
        } elseif ($CardType -eq "Power") {
            $rx = [int](152 * $sx); $ry = [int](176 * $sy); $rw = [int](374 * $sx); $rh = [int](236 * $sy)
        } else {
            $rx = [int](122 * $sx); $ry = [int](174 * $sy); $rw = [int](434 * $sx); $rh = [int](232 * $sy)
        }
        $dst = New-Object System.Drawing.Bitmap(200, 140, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
        $g = [System.Drawing.Graphics]::FromImage($dst)
        $g.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
        $g.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::HighQuality
        $g.DrawImage($src, (New-Object System.Drawing.Rectangle(0, 0, 200, 140)),
                     (New-Object System.Drawing.Rectangle($rx, $ry, $rw, $rh)),
                     [System.Drawing.GraphicsUnit]::Pixel)
        $g.Dispose()
        $dst.Save($DestPath, [System.Drawing.Imaging.ImageFormat]::Png)
        $dst.Dispose()
    } finally {
        $src.Dispose()
    }
}

function Save-ContainedSprite {
    param([string]$SrcPath, [string]$DestPath, [int]$W, [int]$H, [switch]$BottomAlign)
    $raw = [System.Drawing.Bitmap]::FromFile($SrcPath)
    try {
        # Compute non-transparent bounds to remove empty wiki canvas padding
        $minX = $raw.Width; $minY = $raw.Height; $maxX = -1; $maxY = -1
        for ($y = 0; $y -lt $raw.Height; $y += 2) {
            for ($x = 0; $x -lt $raw.Width; $x += 2) {
                if ($raw.GetPixel($x, $y).A -gt 14) {
                    if ($x -lt $minX) { $minX = $x }
                    if ($y -lt $minY) { $minY = $y }
                    if ($x -gt $maxX) { $maxX = $x }
                    if ($y -gt $maxY) { $maxY = $y }
                }
            }
        }
        if ($maxX -le $minX -or $maxY -le $minY) {
            $minX = 0; $minY = 0; $maxX = $raw.Width - 1; $maxY = $raw.Height - 1
        } else {
            $minX = [Math]::Max(0, $minX - 2); $minY = [Math]::Max(0, $minY - 2)
            $maxX = [Math]::Min($raw.Width - 1, $maxX + 2); $maxY = [Math]::Min($raw.Height - 1, $maxY + 2)
        }
        $cw = $maxX - $minX + 1
        $ch = $maxY - $minY + 1

        $pad = if ($BottomAlign) { 6 } else { 4 }
        $availW = $W - 2 * $pad
        $availH = $H - 2 * $pad
        $scale = [Math]::Min($availW / [double]$cw, $availH / [double]$ch)
        $drawW = [Math]::Max(1, [int][Math]::Round($cw * $scale))
        $drawH = [Math]::Max(1, [int][Math]::Round($ch * $scale))
        $dx = [int](($W - $drawW) / 2)
        $dy = if ($BottomAlign) { $H - $pad - $drawH } else { [int](($H - $drawH) / 2) }

        $dst = New-Object System.Drawing.Bitmap($W, $H, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
        $g = [System.Drawing.Graphics]::FromImage($dst)
        $g.Clear([System.Drawing.Color]::Transparent)
        $g.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
        $g.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::HighQuality
        $g.DrawImage($raw, (New-Object System.Drawing.Rectangle($dx, $dy, $drawW, $drawH)),
                     (New-Object System.Drawing.Rectangle($minX, $minY, $cw, $ch)),
                     [System.Drawing.GraphicsUnit]::Pixel)
        $g.Dispose()
        $dst.Save($DestPath, [System.Drawing.Imaging.ImageFormat]::Png)
        $dst.Dispose()
    } finally {
        $raw.Dispose()
    }
}

function Save-SquareEventArt {
    param([string]$SrcPath, [string]$DestPath, [int]$Size = 360)
    $raw = [System.Drawing.Bitmap]::FromFile($SrcPath)
    try {
        $dst = New-Object System.Drawing.Bitmap($Size, $Size, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
        $g = [System.Drawing.Graphics]::FromImage($dst)
        $g.Clear([System.Drawing.Color]::FromArgb(255, 16, 20, 32))
        $g.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
        $g.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::HighQuality
        $scale = [Math]::Max($Size / [double]$raw.Width, $Size / [double]$raw.Height)
        # If very transparent/wide sprite (e.g. Neow), contain instead of cover
        $isSquareish = ([Math]::Abs($raw.Width - $raw.Height) -le [Math]::Max($raw.Width, $raw.Height) * 0.2)
        if (-not $isSquareish) {
            $scale = [Math]::Min($Size / [double]$raw.Width, $Size / [double]$raw.Height)
        }
        $dw = [int][Math]::Round($raw.Width * $scale)
        $dh = [int][Math]::Round($raw.Height * $scale)
        $dx = [int](($Size - $dw) / 2)
        $dy = [int](($Size - $dh) / 2)
        $g.DrawImage($raw, (New-Object System.Drawing.Rectangle($dx, $dy, $dw, $dh)),
                     (New-Object System.Drawing.Rectangle(0, 0, $raw.Width, $raw.Height)),
                     [System.Drawing.GraphicsUnit]::Pixel)
        $g.Dispose()
        $dst.Save($DestPath, [System.Drawing.Imaging.ImageFormat]::Png)
        $dst.Dispose()
    } finally {
        $raw.Dispose()
    }
}

# 1. Card mapping (93 cards)
$cardWiki = @{
    strike_r = @{ f="Strike_R.png"; t="Attack"; p="Strike" }
    defend_r = @{ f="Defend_R.png"; t="Skill"; p="Defend" }
    bash = @{ f="Bash.png"; t="Attack"; p="Bash" }
    anger = @{ f="Anger.png"; t="Attack"; p="Anger" }
    cleave = @{ f="Cleave.png"; t="Attack"; p="Cleave" }
    clothesline = @{ f="Clothesline.png"; t="Attack"; p="Clothesline" }
    headbutt = @{ f="Headbutt.png"; t="Attack"; p="Headbutt" }
    heavy_blade = @{ f="HeavyBlade.png"; t="Attack"; p="Heavy Blade" }
    iron_wave = @{ f="IronWave.png"; t="Attack"; p="Iron Wave" }
    perfected_strike = @{ f="PerfectedStrike.png"; t="Attack"; p="Perfected Strike" }
    pommel_strike = @{ f="PommelStrike.png"; t="Attack"; p="Pommel Strike" }
    sword_boomerang = @{ f="SwordBoomerang.png"; t="Attack"; p="Sword Boomerang" }
    twin_strike = @{ f="TwinStrike.png"; t="Attack"; p="Twin Strike" }
    wild_strike = @{ f="WildStrike.png"; t="Attack"; p="Wild Strike" }
    body_slam = @{ f="BodySlam.png"; t="Attack"; p="Body Slam" }
    armaments = @{ f="Armaments.png"; t="Skill"; p="Armaments" }
    flex = @{ f="Flex.png"; t="Skill"; p="Flex" }
    shrug_it_off = @{ f="ShrugItOff.png"; t="Skill"; p="Shrug it Off" }
    true_grit = @{ f="TrueGrit.png"; t="Skill"; p="True Grit" }
    warcry = @{ f="Warcry.png"; t="Skill"; p="Warcry" }
    blood_for_blood = @{ f="BloodforBlood.png"; t="Attack"; p="Blood for Blood" }
    carnage = @{ f="Carnage.png"; t="Attack"; p="Carnage" }
    hemokinesis = @{ f="Hemokinesis.png"; t="Attack"; p="Hemokinesis" }
    rampage = @{ f="Rampage.png"; t="Attack"; p="Rampage" }
    uppercut = @{ f="Uppercut.png"; t="Attack"; p="Uppercut" }
    whirlwind = @{ f="Whirlwind.png"; t="Attack"; p="Whirlwind" }
    battle_trance = @{ f="BattleTrance.png"; t="Skill"; p="Battle Trance" }
    disarm = @{ f="Disarm.png"; t="Skill"; p="Disarm" }
    entrench = @{ f="Entrench.png"; t="Skill"; p="Entrench" }
    flame_barrier = @{ f="FlameBarrier.png"; t="Skill"; p="Flame Barrier" }
    ghostly_armor = @{ f="GhostlyArmor.png"; t="Skill"; p="Ghostly Armor" }
    power_through = @{ f="PowerThrough.png"; t="Skill"; p="Power Through" }
    seeing_red = @{ f="SeeingRed.png"; t="Skill"; p="Seeing Red" }
    shockwave = @{ f="Shockwave.png"; t="Skill"; p="Shockwave" }
    spot_weakness = @{ f="SpotWeakness.png"; t="Skill"; p="Spot Weakness" }
    combust = @{ f="Combust.png"; t="Power"; p="Combust" }
    dark_embrace = @{ f="DarkEmbrace.png"; t="Power"; p="Dark Embrace" }
    feel_no_pain = @{ f="FeelNoPain.png"; t="Power"; p="Feel No Pain" }
    inflame = @{ f="Inflame.png"; t="Power"; p="Inflame" }
    metallicize = @{ f="Metallicize.png"; t="Power"; p="Metallicize" }
    bludgeon = @{ f="Bludgeon.png"; t="Attack"; p="Bludgeon" }
    feed = @{ f="Feed.png"; t="Attack"; p="Feed" }
    reaper = @{ f="Reaper.png"; t="Attack"; p="Reaper" }
    impervious = @{ f="Impervious.png"; t="Skill"; p="Impervious" }
    limit_break = @{ f="LimitBreak.png"; t="Skill"; p="Limit Break" }
    offering = @{ f="Offering.png"; t="Skill"; p="Offering" }
    barricade = @{ f="Barricade.png"; t="Power"; p="Barricade" }
    demon_form = @{ f="DemonForm.png"; t="Power"; p="Demon Form" }

    shiv = @{ f="Shiv.png"; t="Attack"; p="Shiv" }
    strike_g = @{ f="Strike_G.png"; t="Attack"; p="Strike" }
    defend_g = @{ f="Defend_G.png"; t="Skill"; p="Defend" }
    neutralize = @{ f="Neutralize.png"; t="Attack"; p="Neutralize" }
    survivor = @{ f="Survivor.png"; t="Skill"; p="Survivor" }
    acrobatics = @{ f="Acrobatics.png"; t="Skill"; p="Acrobatics" }
    backflip = @{ f="Backflip.png"; t="Skill"; p="Backflip" }
    bane = @{ f="Bane.png"; t="Attack"; p="Bane" }
    blade_dance = @{ f="BladeDance.png"; t="Skill"; p="Blade Dance" }
    cloak_and_dagger = @{ f="CloakandDagger.png"; t="Skill"; p="Cloak and Dagger" }
    dagger_spray = @{ f="DaggerSpray.png"; t="Attack"; p="Dagger Spray" }
    dagger_throw = @{ f="DaggerThrow.png"; t="Attack"; p="Dagger Throw" }
    deadly_poison = @{ f="DeadlyPoison.png"; t="Skill"; p="Deadly Poison" }
    dodge_and_roll = @{ f="DodgeandRoll.png"; t="Skill"; p="Dodge and Roll" }
    flying_knee = @{ f="FlyingKnee.png"; t="Attack"; p="Flying Knee" }
    piercing_wail = @{ f="PiercingWail.png"; t="Skill"; p="Piercing Wail" }
    poisoned_stab = @{ f="PoisonedStab.png"; t="Attack"; p="Poisoned Stab" }
    prepared = @{ f="Prepared.png"; t="Skill"; p="Prepared" }
    quick_slash = @{ f="QuickSlash.png"; t="Attack"; p="Quick Slash" }
    slice = @{ f="Slice.png"; t="Attack"; p="Slice" }
    sucker_punch = @{ f="SuckerPunch.png"; t="Attack"; p="Sucker Punch" }
    accuracy = @{ f="Accuracy.png"; t="Power"; p="Accuracy" }
    backstab = @{ f="Backstab.png"; t="Attack"; p="Backstab" }
    blur = @{ f="Blur.png"; t="Skill"; p="Blur" }
    bouncing_flask = @{ f="BouncingFlask.png"; t="Skill"; p="Bouncing Flask" }
    catalyst = @{ f="Catalyst.png"; t="Skill"; p="Catalyst" }
    dash = @{ f="Dash.png"; t="Attack"; p="Dash" }
    footwork = @{ f="Footwork.png"; t="Power"; p="Footwork" }
    infinite_blades = @{ f="InfiniteBlades.png"; t="Power"; p="Infinite Blades" }
    leg_sweep = @{ f="LegSweep.png"; t="Skill"; p="Leg Sweep" }
    noxious_fumes = @{ f="NoxiousFumes.png"; t="Power"; p="Noxious Fumes" }
    predator = @{ f="Predator.png"; t="Attack"; p="Predator" }
    skewer = @{ f="Skewer.png"; t="Attack"; p="Skewer" }
    sneaky_strike = @{ f="SneakyStrike.png"; t="Attack"; p="Sneaky Strike" }
    adrenaline = @{ f="Adrenaline.png"; t="Skill"; p="Adrenaline" }
    after_image = @{ f="AfterImage.png"; t="Power"; p="After Image" }
    die_die_die = @{ f="DieDieDie.png"; t="Attack"; p="Die Die Die" }
    envenom = @{ f="Envenom.png"; t="Power"; p="Envenom" }
    glass_knife = @{ f="GlassKnife.png"; t="Attack"; p="Glass Knife" }
    thousand_cuts = @{ f="AThousandCuts.png"; t="Power"; p="A Thousand Cuts" }

    dazed = @{ f="Dazed.png"; t="Status"; p="Dazed" }
    slimed = @{ f="Slimed.png"; t="Status"; p="Slimed" }
    wound = @{ f="Wound.png"; t="Status"; p="Wound" }
    burn = @{ f="Burn.png"; t="Status"; p="Burn" }
    injury = @{ f="Injury.png"; t="Curse"; p="Injury" }
}

# 2. Events (7)
$eventWiki = @{
    event_neow = "Neow.png"
    event_big_fish = "Event_-_Big_Fish.jpg"
    event_the_cleric = "Event_-_The_Cleric.jpg"
    event_golden_idol = "Event_-_Golden_Idol.jpg"
    event_living_wall = "Event_-_Living_Wall.jpg"
    event_shining_light = "Shining_Light.png"
    event_scrap_ooze = "Event_-_Scrap_Ooze.jpg"
}

# 3. Heroes & Monsters (18)
$spriteWiki = @{
    hero_ironclad       = @{ f="Ironclad.png"; w=240; h=280 }
    hero_silent         = @{ f="Silent.png"; w=240; h=280 }
    enemy_jawworm       = @{ f="Jaw-worm-pretty.png"; w=210; h=220 }
    enemy_cultist       = @{ f="Cultist-pretty.png"; w=210; h=220 }
    enemy_red_louse     = @{ f="Louse-red-pretty.png"; w=190; h=180 }
    enemy_green_louse   = @{ f="Louse-green-pretty.png"; w=190; h=180 }
    enemy_acid_slime_m  = @{ f="Acid-slime-m-pretty.png"; w=200; h=190 }
    enemy_acid_slime_l  = @{ f="Acid-slime-l-pretty.png"; w=230; h=220 }
    enemy_spike_slime_m = @{ f="Spike_Slime_M.png"; w=200; h=190 }
    enemy_spike_slime_l = @{ f="Spike-slime-l-pretty.png"; w=230; h=220 }
    enemy_fungibeast    = @{ f="Fungi-beast-pretty.png"; w=210; h=220 }
    enemy_looter        = @{ f="Looter-pretty.png"; w=210; h=220 }
    enemy_gremlin_nob   = @{ f="Gremlin-nob-pretty.png"; w=260; h=270 }
    enemy_lagavulin     = @{ f="Lagavulin-awake-pretty.png"; w=250; h=260 }
    enemy_sentry        = @{ f="Sentry-pretty.png"; w=220; h=250 }
    enemy_boss_slime    = @{ f="Slime-boss-pretty.png"; w=300; h=290 }
    enemy_boss_guardian = @{ f="The-guardian-atk-pretty.png"; w=300; h=290 }
    enemy_boss_hexaghost= @{ f="Hexaghust.png"; w=300; h=290 }
}

# 4. Relics (20) & Potions (10)
$relicWiki = @{
    relic_burning_blood      = "BurningBlood.png"
    relic_ring_of_the_snake  = "RingoftheSnake.png"
    relic_akabeko            = "Akabeko.png"
    relic_anchor             = "Anchor.png"
    relic_bag_of_marbles     = "BagofMarbles.png"
    relic_lantern            = "Lantern.png"
    relic_oddly_smooth_stone = "OddlySmoothStone.png"
    relic_orichalcum         = "Orichalcum.png"
    relic_pen_nib            = "PenNib.png"
    relic_strawberry         = "Strawberry.png"
    relic_vajra              = "Vajra.png"
    relic_smiling_mask       = "SmilingMask.png"
    relic_snecko_skull       = "SnakeSkull.png"
    relic_horn_cleat         = "HornCleat.png"
    relic_meat_on_the_bone   = "MeatontheBone.png"
    relic_paper_phrog        = "PaperFrog.png"
    relic_paper_krane        = "PaperCrane.png"
    relic_torii              = "Torii.png"
    relic_wrist_blade        = "WristBlade.png"
    relic_golden_idol        = "GoldenIdol.png"
}

$potionWiki = @{
    potion_fire      = "FirePotion.png"
    potion_block     = "BlockPotion.png"
    potion_strength  = "StrengthPotion.png"
    potion_dexterity = "DexterityPotion.png"
    potion_weak      = "WeakPotion.png"
    potion_fear      = "FearPotion.png"
    potion_energy    = "EnergyPotion.png"
    potion_swift     = "SwiftPotion.png"
    potion_blood     = "BloodPotion.png"
    potion_fairy     = "FairyinaBottle.png"
}

# 5. Map Icons (7 Room + 3 Boss Emblems)
$mapWiki = @{
    map_monster       = @{ f="MonsterMapIcon.png"; s=72 }
    map_elite         = @{ f="EliteMapIcon.png"; s=72 }
    map_rest          = @{ f="RestMapIcon.png"; s=72 }
    map_shop          = @{ f="ShopMapIcon.png"; s=72 }
    map_treasure      = @{ f="ChestMapIcon.png"; s=72 }
    map_event         = @{ f="EventMapIcon.png"; s=72 }
    map_boss          = @{ f="BossMapIcon.png"; s=84 }
    map_boss_slime    = @{ f="Slime_Boss_icon.png"; s=128 }
    map_boss_guardian = @{ f="The_Guardian.png"; s=128 }
    map_boss_hexaghost= @{ f="Hexaghost.png"; s=128 }
}

# 6. Power Icons (48 x 48)
$powerWiki = @{
    power_strength        = "Icon_Strength.png"
    power_dexterity       = "Icon_Dexterity.png"
    power_vulnerable      = "Icon_Vulnerable.png"
    power_weak            = "Icon_Weak.png"
    power_frail           = "Icon_Frail.png"
    power_ritual          = "Icon_Ritual.png"
    power_enrage          = "Icon_Berserk.png"
    power_metallicize     = "Icon_Metallicize.png"
    power_barricade       = "Icon_Barricade.png"
    power_demon_form      = "Icon_DemonForm.png"
    power_sharp_hide      = "Icon_SharpHide.png"
    power_curl_up         = "Icon_CurlUp.png"
    power_artifact        = "Icon_Artifact.png"
    power_flame_barrier   = "Icon_FlameBarrier.png"
    power_feel_no_pain    = "Icon_FeelNoPain.png"
    power_combust         = "Icon_Combust.png"
    power_dark_embrace    = "Icon_DarkEmbrace.png"
    power_rage            = "Icon_StrengthDown.png"
    power_no_draw         = "Icon_NoDraw.png"
    power_spore_cloud     = "Icon_SporeCloud.png"
    power_mode_shift      = "Icon_ModeShift.png"
    power_poison          = "Icon_Poison.png"
    power_accuracy        = "Icon_Accuracy.png"
    power_noxious_fumes   = "Icon_NoxiousFume.png"
    power_infinite_blades = "Icon_InfiniteBlades.png"
    power_blur            = "Icon_Blur.png"
    power_next_turn_block = "Icon_NextTurnBlock.png"
    power_next_turn_energy= "Icon_EnergizedGreen.png"
    power_next_turn_draw  = "Icon_CardDraw.png"
    power_after_image     = "Icon_AfterImage.png"
    power_thousand_cuts   = "Icon_ThousandCuts.png"
    power_envenom         = "Icon_Envenom.png"
    power_gain_str_eot    = "Icon_Shackled.png"
}

# 7. Intent Icons (64 x 64)
$intentWiki = @{
    intent_attack        = "Intent_-_Aggressive_-_Sword.png"
    intent_attack_buff   = "Intent_-_Attack_Buff.png"
    intent_attack_debuff = "Intent_-_Attack_Debuff.png"
    intent_buff          = "Intent_-_Buff.png"
    intent_defend        = "Intent_-_Buff_-_Defend.png"
    intent_unknown       = "Intent_-_Unknown.png"
}

$allTitles = @()
$allTitles += ($cardWiki.Values | ForEach-Object { $_.f })
$allTitles += $eventWiki.Values
$allTitles += ($spriteWiki.Values | ForEach-Object { $_.f })
$allTitles += $relicWiki.Values
$allTitles += $potionWiki.Values
$allTitles += ($mapWiki.Values | ForEach-Object { $_.f })
$allTitles += $powerWiki.Values
$allTitles += $intentWiki.Values
$allTitles = $allTitles | Select-Object -Unique

Write-Output "Resolving $($allTitles.Count) image URLs via Fandom API..."
$urlMap = Resolve-WikiImageUrls -FileTitles $allTitles

$cardOk = 0; $cardFail = @()
foreach ($id in $cardWiki.Keys) {
    $info = $cardWiki[$id]
    $url = $urlMap[$info.f]
    if (-not $url) {
        $url = Search-WikiImageFallback -Prefix ($info.f -replace '\.png$', '') -PageTitle $info.p
    }
    if (-not $url) {
        $cardFail += $id
        continue
    }
    try {
        $src = Download-CachedFile -Url $url -LocalName ("card_" + $id + ".png")
        Save-CardPortraitCrop -SrcPath $src -DestPath (Join-Path $imgRoot "cards\art_$id.png") -CardType $info.t
        $cardOk++
    } catch {
        $cardFail += "$id ($($_.Exception.Message))"
    }
}

$evOk = 0; $evFail = @()
foreach ($k in $eventWiki.Keys) {
    $f = $eventWiki[$k]
    $url = $urlMap[$f]
    if (-not $url) { $url = Search-WikiImageFallback -Prefix ($f -replace '\.(png|jpg)$','') -PageTitle ($k -replace '^event_','') }
    if (-not $url) { $evFail += $k; continue }
    try {
        $ext = [System.IO.Path]::GetExtension($f)
        $src = Download-CachedFile -Url $url -LocalName ("ev_" + $k + $ext)
        Save-SquareEventArt -SrcPath $src -DestPath (Join-Path $imgRoot "events\$k.png") -Size 360
        $evOk++
    } catch {
        $evFail += "$k ($($_.Exception.Message))"
    }
}

$spOk = 0; $spFail = @()
foreach ($k in $spriteWiki.Keys) {
    $info = $spriteWiki[$k]
    $url = $urlMap[$info.f]
    if (-not $url) { $spFail += $k; continue }
    try {
        $src = Download-CachedFile -Url $url -LocalName ("sp_" + $k + ".png")
        Save-ContainedSprite -SrcPath $src -DestPath (Join-Path $imgRoot "sprites\$k.png") -W $info.w -H $info.h -BottomAlign
        $spOk++
    } catch {
        $spFail += "$k ($($_.Exception.Message))"
    }
}

$relOk = 0; $relFail = @()
foreach ($k in $relicWiki.Keys) {
    $f = $relicWiki[$k]
    $url = $urlMap[$f]
    if (-not $url) { $url = Search-WikiImageFallback -Prefix ($f -replace '\.png$','') -PageTitle "" }
    if (-not $url) { $relFail += $k; continue }
    try {
        $src = Download-CachedFile -Url $url -LocalName ("rel_" + $k + ".png")
        Save-ContainedSprite -SrcPath $src -DestPath (Join-Path $imgRoot "relics\$k.png") -W 64 -H 64
        $relOk++
    } catch {
        $relFail += "$k ($($_.Exception.Message))"
    }
}

$potOk = 0; $potFail = @()
foreach ($k in $potionWiki.Keys) {
    $f = $potionWiki[$k]
    $url = $urlMap[$f]
    if (-not $url) { $url = Search-WikiImageFallback -Prefix ($f -replace '\.png$','') -PageTitle "" }
    if (-not $url) { $potFail += $k; continue }
    try {
        $src = Download-CachedFile -Url $url -LocalName ("pot_" + $k + ".png")
        Save-ContainedSprite -SrcPath $src -DestPath (Join-Path $imgRoot "potions\$k.png") -W 64 -H 64
        $potOk++
    } catch {
        $potFail += "$k ($($_.Exception.Message))"
    }
}

$mapOk = 0; $mapFail = @()
foreach ($k in $mapWiki.Keys) {
    $info = $mapWiki[$k]
    $url = $urlMap[$info.f]
    if (-not $url) { $url = Search-WikiImageFallback -Prefix ($info.f -replace '\.png$','') -PageTitle "" }
    if (-not $url) { $mapFail += $k; continue }
    try {
        $src = Download-CachedFile -Url $url -LocalName ("map_" + $k + ".png")
        Save-ContainedSprite -SrcPath $src -DestPath (Join-Path $imgRoot "map\$k.png") -W $info.s -H $info.s
        $mapOk++
    } catch {
        $mapFail += "$k ($($_.Exception.Message))"
    }
}

$pwOk = 0; $pwFail = @()
foreach ($k in $powerWiki.Keys) {
    $f = $powerWiki[$k]
    $url = $urlMap[$f]
    if (-not $url) { $pwFail += $k; continue }
    try {
        $src = Download-CachedFile -Url $url -LocalName ("pw_" + $k + ".png")
        Save-ContainedSprite -SrcPath $src -DestPath (Join-Path $imgRoot "powers\$k.png") -W 48 -H 48
        $pwOk++
    } catch {
        $pwFail += "$k ($($_.Exception.Message))"
    }
}

$intOk = 0; $intFail = @()
foreach ($k in $intentWiki.Keys) {
    $f = $intentWiki[$k]
    $url = $urlMap[$f]
    if (-not $url) { $intFail += $k; continue }
    try {
        $src = Download-CachedFile -Url $url -LocalName ("int_" + $k + ".png")
        Save-ContainedSprite -SrcPath $src -DestPath (Join-Path $imgRoot "intents\$k.png") -W 64 -H 64
        $intOk++
    } catch {
        $intFail += "$k ($($_.Exception.Message))"
    }
}

Write-Output "SUMMARY: Cards $cardOk/$($cardWiki.Count) | Events $evOk/$($eventWiki.Count) | Sprites $spOk/$($spriteWiki.Count) | Relics $relOk/$($relicWiki.Count) | Potions $potOk/$($potionWiki.Count) | Map $mapOk/$($mapWiki.Count) | Powers $pwOk/$($powerWiki.Count) | Intents $intOk/$($intentWiki.Count)"
if ($cardFail.Count -gt 0)   { Write-Output ("CARD_FAIL: " + ($cardFail -join ", ")) }
if ($evFail.Count -gt 0)     { Write-Output ("EV_FAIL: " + ($evFail -join ", ")) }
if ($spFail.Count -gt 0)     { Write-Output ("SP_FAIL: " + ($spFail -join ", ")) }
if ($relFail.Count -gt 0)    { Write-Output ("REL_FAIL: " + ($relFail -join ", ")) }
if ($potFail.Count -gt 0)    { Write-Output ("POT_FAIL: " + ($potFail -join ", ")) }
if ($mapFail.Count -gt 0)    { Write-Output ("MAP_FAIL: " + ($mapFail -join ", ")) }
if ($pwFail.Count -gt 0)     { Write-Output ("PW_FAIL: " + ($pwFail -join ", ")) }
if ($intFail.Count -gt 0)    { Write-Output ("INT_FAIL: " + ($intFail -join ", ")) }
