$ErrorActionPreference = "Stop"
Add-Type -AssemblyName System.Drawing

$Root = Split-Path -Parent $PSScriptRoot
$CardDir = Join-Path $Root "Resources\images\cards"
$UiDir = Join-Path $Root "Resources\images\ui"
$IntentDir = Join-Path $Root "Resources\images\intents"
$PowerDir = Join-Path $Root "Resources\images\powers"
$MapDir = Join-Path $Root "Resources\images\map"
$RelicDir = Join-Path $Root "Resources\images\relics"
$PotionDir = Join-Path $Root "Resources\images\potions"

foreach ($d in @($CardDir, $UiDir, $IntentDir, $PowerDir, $MapDir, $RelicDir, $PotionDir)) {
    New-Item -ItemType Directory -Force -Path $d | Out-Null
}

function C([int]$a, [int]$r, [int]$g, [int]$b) { return [System.Drawing.Color]::FromArgb($a, $r, $g, $b) }
function P([float]$x, [float]$y) { return [System.Drawing.PointF]::new($x, $y) }
function RF([float]$x, [float]$y, [float]$w, [float]$h) { return [System.Drawing.RectangleF]::new($x, $y, $w, $h) }

function New-Canvas([int]$w, [int]$h) {
    $bmp = New-Object System.Drawing.Bitmap($w, $h, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $g.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::AntiAlias
    $g.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
    $g.PixelOffsetMode = [System.Drawing.Drawing2D.PixelOffsetMode]::HighQuality
    $g.Clear([System.Drawing.Color]::Transparent)
    return @{ Bmp = $bmp; G = $g }
}
function Save-Canvas($c, [string]$path) {
    $c.G.Dispose(); $c.Bmp.Save($path, [System.Drawing.Imaging.ImageFormat]::Png); $c.Bmp.Dispose()
}

function RoundedPath([float]$x, [float]$y, [float]$w, [float]$h, [float]$r) {
    $gp = New-Object System.Drawing.Drawing2D.GraphicsPath
    $d = $r * 2
    $gp.AddArc($x, $y, $d, $d, 180, 90)
    $gp.AddArc($x + $w - $d, $y, $d, $d, 270, 90)
    $gp.AddArc($x + $w - $d, $y + $h - $d, $d, $d, 0, 90)
    $gp.AddArc($x, $y + $h - $d, $d, $d, 90, 90)
    $gp.CloseFigure()
    return $gp
}

function Fill-RoundGrad($g, [float]$x, [float]$y, [float]$w, [float]$h, [float]$r, $c1, $c2, $borderCol, [float]$bw = 3.0) {
    $gp = RoundedPath $x $y $w $h $r
    $br = New-Object System.Drawing.Drawing2D.LinearGradientBrush((RF $x $y $w $h), $c1, $c2, 90)
    $g.FillPath($br, $gp); $br.Dispose()
    if ($bw -gt 0) {
        $pen = New-Object System.Drawing.Pen($borderCol, $bw)
        $g.DrawPath($pen, $gp); $pen.Dispose()
    }
    $gp.Dispose()
}

function Fill-EllipseCol($g, [float]$x, [float]$y, [float]$w, [float]$h, $col) {
    $br = New-Object System.Drawing.SolidBrush($col); $g.FillEllipse($br, $x, $y, $w, $h); $br.Dispose()
}
function Draw-EllipseCol($g, [float]$x, [float]$y, [float]$w, [float]$h, $col, [float]$pw = 2.0) {
    $pen = New-Object System.Drawing.Pen($col, $pw); $g.DrawEllipse($pen, $x, $y, $w, $h); $pen.Dispose()
}
function Fill-Poly($g, [System.Drawing.PointF[]]$pts, $col) {
    $br = New-Object System.Drawing.SolidBrush($col); $g.FillPolygon($br, $pts); $br.Dispose()
}
function Draw-PolyOutline($g, [System.Drawing.PointF[]]$pts, $col, [float]$pw = 2.0) {
    $pen = New-Object System.Drawing.Pen($col, $pw); $pen.LineJoin = [System.Drawing.Drawing2D.LineJoin]::Round
    $g.DrawPolygon($pen, $pts); $pen.Dispose()
}
function Fill-Glow($g, [float]$cx, [float]$cy, [float]$rx, [float]$ry, $centerCol, $edgeCol) {
    $gp = New-Object System.Drawing.Drawing2D.GraphicsPath
    $gp.AddEllipse($cx - $rx, $cy - $ry, $rx * 2, $ry * 2)
    $pgb = New-Object System.Drawing.Drawing2D.PathGradientBrush($gp)
    $pgb.CenterColor = $centerCol; $pgb.SurroundColors = @($edgeCol)
    $g.FillPath($pgb, $gp); $pgb.Dispose(); $gp.Dispose()
}

# ==============================================================================
# 1. CARD FRAMES & BANNERS (240 x 330)
# ==============================================================================
$frameSpecs = @(
    @{ Name = "card_frame_attack.png"; Top = @(138,44,44); Bot = @(72,22,26); Edge = @(208,148,96) },
    @{ Name = "card_frame_skill.png";  Top = @(44,86,128); Bot = @(22,44,72); Edge = @(154,194,225) },
    @{ Name = "card_frame_power.png";  Top = @(106,68,142);Bot = @(52,32,76); Edge = @(232,196,102) },
    @{ Name = "card_frame_status.png"; Top = @(78,82,88);  Bot = @(42,44,48); Edge = @(152,158,166) },
    @{ Name = "card_frame_curse.png";  Top = @(58,28,74);  Bot = @(26,14,36); Edge = @(165,92,195) },
    @{ Name = "card_frame_silent_attack.png"; Top = @(32,102,72); Bot = @(18,52,38); Edge = @(134,218,168) },
    @{ Name = "card_frame_silent_skill.png";  Top = @(28,94,104); Bot = @(14,48,56); Edge = @(126,216,220) },
    @{ Name = "card_frame_silent_power.png";  Top = @(42,106,82); Bot = @(20,54,42); Edge = @(232,202,108) }
)

foreach ($fs in $frameSpecs) {
    $c = New-Canvas 240 330; $g = $c.G
    Fill-RoundGrad $g 4 4 232 322 14 (C 255 $fs.Top[0] $fs.Top[1] $fs.Top[2]) (C 255 $fs.Bot[0] $fs.Bot[1] $fs.Bot[2]) (C 255 $fs.Edge[0] $fs.Edge[1] $fs.Edge[2]) 4
    # Inner portrait recess
    Fill-RoundGrad $g 18 48 204 142 6 (C 255 18 16 20) (C 255 10 10 14) (C 255 72 64 58) 2
    # Description dark parchment box
    Fill-RoundGrad $g 18 202 204 112 8 (C 240 30 28 36) (C 240 18 17 22) (C 200 120 110 96) 2
    Save-Canvas $c (Join-Path $CardDir $fs.Name)
}

# card_glow.png
& {
    $c = New-Canvas 260 350; $g = $c.G
    $gp = RoundedPath 6 6 248 338 18
    $pen = New-Object System.Drawing.Pen((C 180 120 255 170), 10); $g.DrawPath($pen, $gp); $pen.Dispose()
    $pen2 = New-Object System.Drawing.Pen((C 255 170 255 215), 4); $g.DrawPath($pen2, $gp); $pen2.Dispose()
    $gp.Dispose()
    Save-Canvas $c (Join-Path $CardDir "card_glow.png")
}

# Rarity banners (216 x 34)
foreach ($bs in @(
    @{ Name = "banner_common.png";   C1 = @(145,148,156); C2 = @(92,96,104);  Ed = @(205,210,218) },
    @{ Name = "banner_uncommon.png"; C1 = @(82,175,215);  C2 = @(42,110,152); Ed = @(165,232,255) },
    @{ Name = "banner_rare.png";     C1 = @(238,194,76);  C2 = @(168,120,28); Ed = @(255,235,148) }
)) {
    $c = New-Canvas 216 34; $g = $c.G
    Fill-RoundGrad $g 2 2 212 30 6 (C 255 $bs.C1[0] $bs.C1[1] $bs.C1[2]) (C 255 $bs.C2[0] $bs.C2[1] $bs.C2[2]) (C 255 $bs.Ed[0] $bs.Ed[1] $bs.Ed[2]) 2
    Save-Canvas $c (Join-Path $CardDir $bs.Name)
}

# cost_orb.png (54 x 54)
& {
    $c = New-Canvas 54 54; $g = $c.G
    Fill-Glow $g 27 27 26 26 (C 180 255 160 40) (C 0 255 120 20)
    Fill-EllipseCol $g 5 5 44 44 (C 255 212 104 34)
    Draw-EllipseCol $g 5 5 44 44 (C 255 255 224 140) 3
    Save-Canvas $c (Join-Path $CardDir "cost_orb.png")
}

# ==============================================================================
# 2. UI ELEMENTS
# ==============================================================================
# energy_orb.png (96 x 96)
& {
    $c = New-Canvas 96 96; $g = $c.G
    Fill-Glow $g 48 48 47 47 (C 190 255 110 35) (C 0 180 40 10)
    $br = New-Object System.Drawing.Drawing2D.LinearGradientBrush((RF 10 10 76 76), (C 255 245 140 52), (C 255 165 42 18), 90)
    $g.FillEllipse($br, 10, 10, 76, 76); $br.Dispose()
    Draw-EllipseCol $g 10 10 76 76 (C 255 255 218 125) 4
    Save-Canvas $c (Join-Path $UiDir "energy_orb.png")
}

# btn_end_turn.png (170 x 56) & btn_primary.png (220 x 56)
& {
    $c = New-Canvas 170 56; $g = $c.G
    Fill-RoundGrad $g 3 3 164 50 10 (C 255 58 106 142) (C 255 28 56 86) (C 255 162 214 242) 3
    Save-Canvas $c (Join-Path $UiDir "btn_end_turn.png")

    $c2 = New-Canvas 220 56; $g2 = $c2.G
    Fill-RoundGrad $g2 3 3 214 50 10 (C 255 132 54 44) (C 255 74 26 22) (C 255 228 184 104) 3
    Save-Canvas $c2 (Join-Path $UiDir "btn_primary.png")
}

# panel_dark.png (120 x 120, 9-slice friendly)
& {
    $c = New-Canvas 120 120; $g = $c.G
    Fill-RoundGrad $g 2 2 116 116 12 (C 238 30 32 42) (C 238 18 20 28) (C 235 168 148 104) 3
    Save-Canvas $c (Join-Path $UiDir "panel_dark.png")
}

# ui_heart.png (40 x 40), ui_gold.png (40 x 40), ui_block.png (44 x 48)
& {
    $c = New-Canvas 40 40; $g = $c.G
    $gp = New-Object System.Drawing.Drawing2D.GraphicsPath
    $gp.AddEllipse(5, 7, 16, 16); $gp.AddEllipse(19, 7, 16, 16)
    Fill-Poly $g @((P 6 18), (P 34 18), (P 20 35)) (C 255 215 48 56)
    Fill-EllipseCol $g 5 7 16 16 (C 255 225 56 64); Fill-EllipseCol $g 19 7 16 16 (C 255 215 48 56)
    $gp.Dispose(); Save-Canvas $c (Join-Path $UiDir "ui_heart.png")

    $c2 = New-Canvas 40 40; $g2 = $c2.G
    Fill-EllipseCol $g2 5 5 30 30 (C 255 235 186 52)
    Draw-EllipseCol $g2 5 5 30 30 (C 255 154 104 20) 3
    Draw-EllipseCol $g2 10 10 20 20 (C 255 255 225 120) 2
    Save-Canvas $c2 (Join-Path $UiDir "ui_gold.png")

    $c3 = New-Canvas 44 48; $g3 = $c3.G
    $sh = @((P 22 4), (P 40 12), (P 37 32), (P 22 44), (P 7 32), (P 4 12))
    Fill-Poly $g3 $sh (C 255 72 158 228); Draw-PolyOutline $g3 $sh (C 255 205 238 255) 3
    Save-Canvas $c3 (Join-Path $UiDir "ui_block.png")
}

# Pile & HUD icons (64 x 64)
foreach ($ps in @(
    @{ Name = "pile_draw.png";    C1 = @(66,118,168); C2 = @(38,70,108) },
    @{ Name = "pile_discard.png"; C1 = @(138,88,68);  C2 = @(84,48,38) },
    @{ Name = "pile_exhaust.png"; C1 = @(96,72,118);  C2 = @(54,38,68) }
)) {
    $c = New-Canvas 64 64; $g = $c.G
    Fill-RoundGrad $g 14 14 36 42 5 (C 255 $ps.C2[0] $ps.C2[1] $ps.C2[2]) (C 255 20 20 26) (C 255 190 190 205) 2
    Fill-RoundGrad $g 20 8 36 42 5 (C 255 $ps.C1[0] $ps.C1[1] $ps.C1[2]) (C 255 $ps.C2[0] $ps.C2[1] $ps.C2[2]) (C 255 225 225 235) 2
    Save-Canvas $c (Join-Path $UiDir $ps.Name)
}
& {
    $c = New-Canvas 48 48; $g = $c.G
    Fill-RoundGrad $g 6 8 36 32 4 (C 255 196 168 118) (C 255 148 118 76) (C 255 90 68 38) 2
    $p = New-Object System.Drawing.Pen((C 255 150 40 35), 2); $g.DrawLine($p, 14, 30, 22, 18); $g.DrawLine($p, 22, 18, 34, 24); $p.Dispose()
    Save-Canvas $c (Join-Path $UiDir "hud_map.png")

    $c2 = New-Canvas 48 48; $g2 = $c2.G
    Fill-RoundGrad $g2 8 10 22 30 3 (C 255 82 118 165) (C 255 48 74 110) (C 255 215 225 240) 2
    Fill-RoundGrad $g2 18 6 22 30 3 (C 255 162 64 64) (C 255 104 38 38) (C 255 235 205 165) 2
    Save-Canvas $c2 (Join-Path $UiDir "hud_deck.png")
}

# arrow_segment.png (22 x 22) & arrow_head.png (48 x 48)
& {
    $c = New-Canvas 22 22; $g = $c.G
    Fill-EllipseCol $g 3 3 16 16 (C 245 255 255 255)
    Draw-EllipseCol $g 3 3 16 16 (C 255 140 140 140) 2
    Save-Canvas $c (Join-Path $UiDir "arrow_segment.png")

    $c2 = New-Canvas 48 48; $g2 = $c2.G
    $ah = @((P 24 4), (P 44 40), (P 24 31), (P 4 40))
    Fill-Poly $g2 $ah (C 255 255 255 255); Draw-PolyOutline $g2 $ah (C 255 110 110 110) 2
    Save-Canvas $c2 (Join-Path $UiDir "arrow_head.png")
}

# shop_rug.png (980 x 520)
& {
    $c = New-Canvas 980 520; $g = $c.G
    Fill-RoundGrad $g 8 8 964 504 18 (C 245 108 32 42) (C 245 68 18 28) (C 255 212 168 72) 6
    Fill-RoundGrad $g 26 26 928 468 12 (C 235 84 24 34) (C 235 54 14 24) (C 180 212 168 72) 2
    Save-Canvas $c (Join-Path $UiDir "shop_rug.png")
}

# chest_closed.png & chest_open.png (220 x 180)
& {
    $c = New-Canvas 220 180; $g = $c.G
    Fill-RoundGrad $g 30 78 160 84 8 (C 255 124 78 38) (C 255 78 48 22) (C 255 214 176 76) 4
    Fill-RoundGrad $g 24 38 172 48 16 (C 255 154 98 48) (C 255 104 62 30) (C 255 224 186 86) 4
    Fill-RoundGrad $g 96 68 28 32 4 (C 255 235 196 86) (C 255 168 126 36) (C 255 70 50 20) 2
    Save-Canvas $c (Join-Path $UiDir "chest_closed.png")

    $c2 = New-Canvas 220 180; $g2 = $c2.G
    Fill-Glow $g2 110 78 90 65 (C 210 255 215 90) (C 0 255 180 40)
    Fill-RoundGrad $g2 30 82 160 80 8 (C 255 124 78 38) (C 255 78 48 22) (C 255 214 176 76) 4
    Fill-RoundGrad $g2 24 18 172 44 14 (C 255 154 98 48) (C 255 104 62 30) (C 255 224 186 86) 4
    Save-Canvas $c2 (Join-Path $UiDir "chest_open.png")
}

# sale_tag.png (76 x 30)
& {
    $c = New-Canvas 76 30; $g = $c.G
    Fill-RoundGrad $g 2 2 72 26 6 (C 255 225 46 46) (C 255 162 24 24) (C 255 255 220 120) 2
    Save-Canvas $c (Join-Path $UiDir "sale_tag.png")
}

# ==============================================================================
# 3. INTENT ICONS (64 x 64)
# ==============================================================================
$intents = @("intent_attack", "intent_attack_defend", "intent_attack_debuff", "intent_attack_buff", "intent_defend", "intent_buff", "intent_debuff", "intent_sleep", "intent_unknown")
foreach ($in in $intents) {
    $c = New-Canvas 64 64; $g = $c.G
    switch ($in) {
        "intent_attack" {
            Fill-Poly $g @((P 12 50), (P 50 10), (P 54 14), (P 18 54)) (C 255 235 84 74)
            Fill-Poly $g @((P 14 42), (P 22 50), (P 10 54)) (C 255 215 178 72)
        }
        "intent_attack_defend" {
            $sh = @((P 36 12), (P 54 20), (P 50 42), (P 36 54), (P 22 42), (P 18 20))
            Fill-Poly $g $sh (C 255 76 164 230)
            Fill-Poly $g @((P 10 50), (P 46 12), (P 50 16), (P 16 54)) (C 255 240 88 78)
        }
        "intent_attack_debuff" {
            Fill-Poly $g @((P 12 50), (P 50 10), (P 54 14), (P 18 54)) (C 255 235 84 74)
            Fill-EllipseCol $g 34 32 22 22 (C 255 148 196 72)
        }
        "intent_attack_buff" {
            Fill-Poly $g @((P 12 50), (P 50 10), (P 54 14), (P 18 54)) (C 255 235 84 74)
            Fill-Poly $g @((P 44 28), (P 56 42), (P 32 42)) (C 255 255 196 58)
        }
        "intent_defend" {
            $sh = @((P 32 8), (P 54 18), (P 50 42), (P 32 56), (P 14 42), (P 10 18))
            Fill-Poly $g $sh (C 255 74 162 232); Draw-PolyOutline $g $sh (C 255 215 240 255) 3
        }
        "intent_buff" {
            Fill-Poly $g @((P 32 10), (P 52 34), (P 40 34), (P 40 54), (P 24 54), (P 24 34), (P 12 34)) (C 255 255 192 54)
        }
        "intent_debuff" {
            Fill-EllipseCol $g 14 14 36 36 (C 255 142 204 72)
            Draw-EllipseCol $g 14 14 36 36 (C 255 220 255 170) 3
        }
        "intent_sleep" {
            $f = New-Object System.Drawing.Font("Arial", 20, [System.Drawing.FontStyle]::Bold)
            $br = New-Object System.Drawing.SolidBrush((C 255 162 214 255))
            $g.DrawString("Zzz", $f, $br, 8, 18); $br.Dispose(); $f.Dispose()
        }
        "intent_unknown" {
            $f = New-Object System.Drawing.Font("Arial", 28, [System.Drawing.FontStyle]::Bold)
            $br = New-Object System.Drawing.SolidBrush((C 255 235 205 90))
            $g.DrawString("?", $f, $br, 18, 10); $br.Dispose(); $f.Dispose()
        }
    }
    Save-Canvas $c (Join-Path $IntentDir ($in + ".png"))
}

# ==============================================================================
# 4. POWER ICONS (48 x 48)
# ==============================================================================
$powers = @(
    @{ N="power_strength";     Col=@(225,74,62);   Sym="S" },
    @{ N="power_dexterity";    Col=@(74,188,128);  Sym="D" },
    @{ N="power_vulnerable";   Col=@(225,134,54);  Sym="V" },
    @{ N="power_weak";         Col=@(142,158,86);  Sym="W" },
    @{ N="power_frail";        Col=@(124,142,168); Sym="F" },
    @{ N="power_ritual";       Col=@(162,84,218);  Sym="R" },
    @{ N="power_enrage";       Col=@(242,56,56);   Sym="E" },
    @{ N="power_metallicize";  Col=@(152,168,186); Sym="M" },
    @{ N="power_barricade";    Col=@(78,162,228);  Sym="B" },
    @{ N="power_demon_form";   Col=@(196,44,58);   Sym="DF" },
    @{ N="power_sharp_hide";   Col=@(210,148,72);  Sym="SH" },
    @{ N="power_curl_up";      Col=@(205,94,82);   Sym="CU" },
    @{ N="power_artifact";     Col=@(228,198,92);  Sym="A" },
    @{ N="power_flame_barrier";Col=@(255,126,48);  Sym="FB" },
    @{ N="power_feel_no_pain"; Col=@(112,168,218); Sym="FP" },
    @{ N="power_combust";      Col=@(235,88,42);   Sym="C" },
    @{ N="power_dark_embrace"; Col=@(142,84,186);  Sym="DE" },
    @{ N="power_berserk";      Col=@(218,56,74);   Sym="BK" },
    @{ N="power_brutality";    Col=@(186,36,48);   Sym="BR" },
    @{ N="power_rage";         Col=@(228,108,52);  Sym="RG" },
    @{ N="power_spore_cloud";  Col=@(126,184,84);  Sym="SC" },
    @{ N="power_mode_shift";   Col=@(196,154,84);  Sym="MS" },
    @{ N="power_no_draw";      Col=@(128,128,138); Sym="ND" },
    @{ N="power_poison";       Col=@(78,196,64);   Sym="P" },
    @{ N="power_accuracy";     Col=@(112,218,178); Sym="AC" },
    @{ N="power_noxious_fumes";Col=@(86,178,62);   Sym="NF" },
    @{ N="power_infinite_blades";Col=@(94,196,152);Sym="IB" },
    @{ N="power_blur";         Col=@(72,168,205);  Sym="BL" },
    @{ N="power_after_image";  Col=@(96,212,188);  Sym="AI" },
    @{ N="power_thousand_cuts";Col=@(184,212,92);  Sym="TC" },
    @{ N="power_envenom";      Col=@(96,204,78);   Sym="EV" },
    @{ N="power_next_turn_block";Col=@(82,168,224);Sym="NB" },
    @{ N="power_next_turn_energy";Col=@(235,198,64);Sym="NE" },
    @{ N="power_next_turn_draw";Col=@(118,204,228);Sym="ND2" },
    @{ N="power_gain_str_eot"; Col=@(218,92,84);   Sym="GS" }
)
foreach ($pw in $powers) {
    $c = New-Canvas 48 48; $g = $c.G
    Fill-RoundGrad $g 4 4 40 40 8 (C 255 $pw.Col[0] $pw.Col[1] $pw.Col[2]) (C 255 ([int]($pw.Col[0]*0.45)) ([int]($pw.Col[1]*0.45)) ([int]($pw.Col[2]*0.45))) (C 255 235 235 245) 2
    $fsize = if ($pw.Sym.Length -gt 1) { 14 } else { 18 }
    $f = New-Object System.Drawing.Font("Arial", $fsize, [System.Drawing.FontStyle]::Bold)
    $sf = New-Object System.Drawing.StringFormat; $sf.Alignment = "Center"; $sf.LineAlignment = "Center"
    $br = New-Object System.Drawing.SolidBrush((C 255 250 250 250))
    $g.DrawString($pw.Sym, $f, $br, (RF 4 4 40 40), $sf)
    $br.Dispose(); $sf.Dispose(); $f.Dispose()
    Save-Canvas $c (Join-Path $PowerDir ($pw.N + ".png"))
}

# ==============================================================================
# 5. MAP ICONS (64 x 64)
# ==============================================================================
foreach ($ms in @(
    @{ N="map_monster";  C=@(175,66,66);  T="M" },
    @{ N="map_elite";    C=@(218,136,42); T="E" },
    @{ N="map_rest";     C=@(235,108,44); T="R" },
    @{ N="map_shop";     C=@(228,194,68); T="$" },
    @{ N="map_treasure"; C=@(218,162,64); T="T" },
    @{ N="map_event";    C=@(92,158,218); T="?" },
    @{ N="map_boss";     C=@(196,42,74);  T="B" }
)) {
    $c = New-Canvas 64 64; $g = $c.G
    Fill-EllipseCol $g 8 8 48 48 (C 255 $ms.C[0] $ms.C[1] $ms.C[2])
    Draw-EllipseCol $g 8 8 48 48 (C 255 245 225 185) 3
    $f = New-Object System.Drawing.Font("Arial", 22, [System.Drawing.FontStyle]::Bold)
    $sf = New-Object System.Drawing.StringFormat; $sf.Alignment = "Center"; $sf.LineAlignment = "Center"
    $br = New-Object System.Drawing.SolidBrush((C 255 250 246 235))
    $g.DrawString($ms.T, $f, $br, (RF 8 8 48 48), $sf)
    $br.Dispose(); $sf.Dispose(); $f.Dispose()
    Save-Canvas $c (Join-Path $MapDir ($ms.N + ".png"))
}
& {
    $c = New-Canvas 76 76; $g = $c.G
    Draw-EllipseCol $g 6 6 64 64 (C 255 255 215 80) 4
    Save-Canvas $c (Join-Path $MapDir "map_ring.png")

    $c2 = New-Canvas 64 64; $g2 = $c2.G
    $p = New-Object System.Drawing.Pen((C 255 95 235 125), 6)
    $g2.DrawLine($p, 14, 34, 26, 48); $g2.DrawLine($p, 26, 48, 50, 18); $p.Dispose()
    Save-Canvas $c2 (Join-Path $MapDir "map_check.png")
}

# ==============================================================================
# 6. RELICS (64 x 64) & POTIONS (64 x 64)
# ==============================================================================
$relics = @(
    @{ N="relic_burning_blood";      C=@(205,42,48) },
    @{ N="relic_akabeko";            C=@(198,64,46) },
    @{ N="relic_anchor";             C=@(94,132,168) },
    @{ N="relic_bag_of_marbles";     C=@(88,162,196) },
    @{ N="relic_lantern";            C=@(235,184,72) },
    @{ N="relic_vajra";              C=@(218,168,58) },
    @{ N="relic_oddly_smooth_stone"; C=@(138,164,154) },
    @{ N="relic_orichalcum";         C=@(94,184,154) },
    @{ N="relic_pen_nib";            C=@(172,178,194) },
    @{ N="relic_paper_phrog";        C=@(124,186,86) },
    @{ N="relic_meat_on_the_bone";   C=@(178,76,62) },
    @{ N="relic_horn_cleat";         C=@(162,148,118) },
    @{ N="relic_torii";              C=@(208,58,48) },
    @{ N="relic_smiling_mask";       C=@(224,218,196) },
    @{ N="relic_golden_idol";        C=@(242,196,54) },
    @{ N="relic_strawberry";         C=@(218,54,78) },
    @{ N="relic_ring_of_the_snake";  C=@(64,186,112) },
    @{ N="relic_snecko_skull";       C=@(132,196,86) },
    @{ N="relic_wrist_blade";        C=@(152,208,186) },
    @{ N="relic_paper_krane";        C=@(96,204,148) }
)
foreach ($rl in $relics) {
    $c = New-Canvas 64 64; $g = $c.G
    Fill-Glow $g 32 32 30 30 (C 120 $rl.C[0] $rl.C[1] $rl.C[2]) (C 0 0 0 0)
    Fill-EllipseCol $g 12 12 40 40 (C 255 $rl.C[0] $rl.C[1] $rl.C[2])
    Draw-EllipseCol $g 12 12 40 40 (C 255 245 225 165) 3
    Fill-EllipseCol $g 22 20 14 10 (C 110 255 255 255)
    Save-Canvas $c (Join-Path $RelicDir ($rl.N + ".png"))
}

$potions = @(
    @{ N="potion_fire";      C=@(235,88,42) },
    @{ N="potion_block";     C=@(74,158,228) },
    @{ N="potion_strength";  C=@(218,54,54) },
    @{ N="potion_dexterity"; C=@(74,196,128) },
    @{ N="potion_weak";      C=@(152,172,72) },
    @{ N="potion_fear";      C=@(228,136,48) },
    @{ N="potion_energy";    C=@(245,212,68) },
    @{ N="potion_swift";     C=@(112,218,242) },
    @{ N="potion_blood";     C=@(186,28,46) },
    @{ N="potion_fairy";     C=@(235,148,225) }
)
foreach ($pt in $potions) {
    $c = New-Canvas 64 64; $g = $c.G
    # Cork & bottle neck
    Fill-RoundGrad $g 24 8 16 10 2 (C 255 164 112 64) (C 255 112 72 38) (C 255 72 48 24) 2
    Fill-RoundGrad $g 22 16 20 12 3 (C 200 185 215 235) (C 200 140 175 195) (C 255 225 235 245) 2
    # Flask body
    Fill-EllipseCol $g 12 24 40 32 (C 245 $pt.C[0] $pt.C[1] $pt.C[2])
    Draw-EllipseCol $g 12 24 40 32 (C 255 225 238 250) 3
    Fill-EllipseCol $g 20 30 10 8 (C 145 255 255 255)
    Save-Canvas $c (Join-Path $PotionDir ($pt.N + ".png"))
}

Write-Output "UI assets generated successfully."

