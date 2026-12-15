param([string]$ProjectRoot = "e:\testspire2")
$ErrorActionPreference = "Stop"
Add-Type -AssemblyName System.Drawing

$UiDir   = Join-Path $ProjectRoot "Resources\images\ui"
$CardDir = Join-Path $ProjectRoot "Resources\images\cards"
$MapDir  = Join-Path $ProjectRoot "Resources\images\map"
$BgDir   = Join-Path $ProjectRoot "Resources\images\bg"
foreach ($d in @($UiDir, $CardDir, $MapDir, $BgDir)) {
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

function Draw-OrnateButton([string]$path, [int]$w, [int]$h, $topCol, $midCol, $botCol, $outerRim, $innerRim, [bool]$pressed) {
    $c = New-Canvas $w $h; $g = $c.G
    $yOff = if ($pressed) { 2 } else { 0 }

    if (-not $pressed) {
        $shPath = RoundedPath 3 6 ($w - 6) ($h - 8) 12
        $shBr = New-Object System.Drawing.SolidBrush((C 130 6 6 10))
        $g.FillPath($shBr, $shPath); $shBr.Dispose(); $shPath.Dispose()
    }

    $bodyPath = RoundedPath 3 (3 + $yOff) ($w - 6) ($h - 8) 12
    $lg = New-Object System.Drawing.Drawing2D.LinearGradientBrush((RF 3 (3 + $yOff) ($w - 6) ($h - 8)), $topCol, $botCol, 90)
    $cb = New-Object System.Drawing.Drawing2D.ColorBlend
    $cb.Colors = @($topCol, $midCol, $botCol)
    $cb.Positions = @(0.0, 0.45, 1.0)
    $lg.InterpolationColors = $cb
    $g.FillPath($lg, $bodyPath); $lg.Dispose()

    $g.SetClip($bodyPath)
    $glBr = New-Object System.Drawing.Drawing2D.LinearGradientBrush((RF 3 (3 + $yOff) ($w - 6) 18), (C 72 255 245 220), (C 0 255 245 220), 90)
    $g.FillRectangle($glBr, 4, (3 + $yOff), ($w - 8), 18); $glBr.Dispose()
    $g.ResetClip()

    $pOut = New-Object System.Drawing.Pen($outerRim, 3.0)
    $g.DrawPath($pOut, $bodyPath); $pOut.Dispose()
    $bodyPath.Dispose()

    $inPath = RoundedPath 8 (8 + $yOff) ($w - 16) ($h - 18) 8
    $pIn = New-Object System.Drawing.Pen($innerRim, 1.4)
    $g.DrawPath($pIn, $inPath); $pIn.Dispose(); $inPath.Dispose()

    $rvBr = New-Object System.Drawing.SolidBrush($outerRim)
    foreach ($pt in @((P 14 (14 + $yOff)), (P ($w - 14) (14 + $yOff)), (P 14 ($h - 16 + $yOff)), (P ($w - 14) ($h - 16 + $yOff)))) {
        $diamond = @((P $pt.X ($pt.Y - 3.5)), (P ($pt.X + 3.5) $pt.Y), (P $pt.X ($pt.Y + 3.5)), (P ($pt.X - 3.5) $pt.Y))
        $g.FillPolygon($rvBr, $diamond)
    }
    $rvBr.Dispose()
    Save-Canvas $c $path
}

# 1. Buttons (normal & pressed)
Draw-OrnateButton (Join-Path $UiDir "btn_primary.png") 240 60 (C 255 156 62 48) (C 255 118 38 30) (C 255 68 20 18) (C 255 236 196 106) (C 160 255 224 148) $false
Draw-OrnateButton (Join-Path $UiDir "btn_primary_pressed.png") 240 60 (C 255 110 38 30) (C 255 82 24 20) (C 255 52 14 14) (C 255 212 168 82) (C 130 230 190 110) $true
Draw-OrnateButton (Join-Path $UiDir "btn_end_turn.png") 190 60 (C 255 66 112 152) (C 255 44 76 110) (C 255 24 44 70) (C 255 178 218 242) (C 145 140 198 232) $false
Draw-OrnateButton (Join-Path $UiDir "btn_end_turn_pressed.png") 190 60 (C 255 46 82 118) (C 255 30 56 86) (C 255 18 34 56) (C 255 142 188 218) (C 120 120 175 210) $true

# 2. Ornate Gothic Panel (160 x 160 for 9-slice insets 24)
& {
    $c = New-Canvas 160 160; $g = $c.G
    $gp = RoundedPath 3 3 154 154 14
    $lg = New-Object System.Drawing.Drawing2D.LinearGradientBrush((RF 3 3 154 154), (C 242 30 34 48), (C 246 15 18 26), 90)
    $g.FillPath($lg, $gp); $lg.Dispose()
    $pOuter = New-Object System.Drawing.Pen((C 245 176 152 100), 3.2); $g.DrawPath($pOuter, $gp); $pOuter.Dispose()
    $gp.Dispose()

    $inGp = RoundedPath 9 9 142 142 10
    $pInner = New-Object System.Drawing.Pen((C 150 220 192 128), 1.4); $g.DrawPath($pInner, $inGp); $pInner.Dispose(); $inGp.Dispose()

    $rvBr = New-Object System.Drawing.SolidBrush((C 235 216 184 114))
    foreach ($pt in @((P 15 15), (P 145 15), (P 15 145), (P 145 145))) {
        $g.FillPolygon($rvBr, @((P $pt.X ($pt.Y - 4)), (P ($pt.X + 4) $pt.Y), (P $pt.X ($pt.Y + 4)), (P ($pt.X - 4) $pt.Y)))
    }
    $rvBr.Dispose()
    Save-Canvas $c (Join-Path $UiDir "panel_dark.png")
}

# 3. Aged Parchment Spire Map Background (1280 x 720)
& {
    $c = New-Canvas 1280 720; $g = $c.G
    $bgBr = New-Object System.Drawing.Drawing2D.LinearGradientBrush((RF 0 0 1280 720), (C 255 22 18 16), (C 255 12 10 12), 90)
    $g.FillRectangle($bgBr, 0, 0, 1280, 720); $bgBr.Dispose()

    $sx = 182; $sy = 14; $sw = 876; $sh = 692
    $shBr = New-Object System.Drawing.SolidBrush((C 175 4 3 4))
    $g.FillRectangle($shBr, ($sx + 6), ($sy + 6), $sw, $sh); $shBr.Dispose()

    $pPath = RoundedPath $sx $sy $sw $sh 12
    $pGrad = New-Object System.Drawing.Drawing2D.PathGradientBrush($pPath)
    $pGrad.CenterColor = (C 255 218 194 148)
    $pGrad.SurroundColors = @((C 255 174 144 102))
    $g.FillPath($pGrad, $pPath); $pGrad.Dispose()

    $g.SetClip($pPath)
    $foldPen = New-Object System.Drawing.Pen((C 42 110 78 44), 1.5)
    for ($fy = 80; $fy -lt 700; $fy += 96) {
        $g.DrawLine($foldPen, $sx, $fy, ($sx + $sw), $fy)
    }
    $foldPen.Dispose()
    $rng = New-Object System.Random(4242)
    for ($k = 0; $k -lt 45; $k++) {
        $rx = $rng.Next($sx + 40, $sx + $sw - 40)
        $ry = $rng.Next($sy + 40, $sy + $sh - 40)
        $rad = $rng.Next(45, 130)
        $alpha = $rng.Next(10, 22)
        $sgp = New-Object System.Drawing.Drawing2D.GraphicsPath
        $sgp.AddEllipse(($rx - $rad), ($ry - $rad), ($rad * 2), ($rad * 2))
        $spg = New-Object System.Drawing.Drawing2D.PathGradientBrush($sgp)
        $spg.CenterColor = (C $alpha 122 86 48); $spg.SurroundColors = @((C 0 122 86 48))
        $g.FillPath($spg, $sgp); $spg.Dispose(); $sgp.Dispose()
    }
    $g.ResetClip()

    $pPen1 = New-Object System.Drawing.Pen((C 255 98 72 42), 4.0); $g.DrawPath($pPen1, $pPath); $pPen1.Dispose()
    $pPath.Dispose()
    $inScroll = RoundedPath ($sx + 10) ($sy + 10) ($sw - 20) ($sh - 20) 8
    $pPen2 = New-Object System.Drawing.Pen((C 145 104 74 42), 1.8); $g.DrawPath($pPen2, $inScroll); $pPen2.Dispose(); $inScroll.Dispose()

    Save-Canvas $c (Join-Path $BgDir "bg_map.png")
}

# 4. Ornate Map Ring (88x88) & Red Ink Visited Circle (84x84)
& {
    $c = New-Canvas 88 88; $g = $c.G
    $gp = New-Object System.Drawing.Drawing2D.GraphicsPath
    $gp.AddEllipse(4, 4, 80, 80)
    $pgb = New-Object System.Drawing.Drawing2D.PathGradientBrush($gp)
    $pgb.CenterColor = (C 120 255 215 80); $pgb.SurroundColors = @((C 0 255 190 40))
    $g.FillPath($pgb, $gp); $pgb.Dispose(); $gp.Dispose()
    $p1 = New-Object System.Drawing.Pen((C 255 255 218 96), 4.0); $g.DrawEllipse($p1, 10, 10, 68, 68); $p1.Dispose()
    $p2 = New-Object System.Drawing.Pen((C 220 255 244 172), 1.8); $g.DrawEllipse($p2, 15, 15, 58, 58); $p2.Dispose()
    $tb = New-Object System.Drawing.SolidBrush((C 255 255 234 136))
    $g.FillPolygon($tb, @((P 44 2), (P 48 11), (P 44 14), (P 40 11)))
    $g.FillPolygon($tb, @((P 44 86), (P 48 77), (P 44 74), (P 40 77)))
    $g.FillPolygon($tb, @((P 2 44), (P 11 40), (P 14 44), (P 11 48)))
    $g.FillPolygon($tb, @((P 86 44), (P 77 40), (P 74 44), (P 77 48)))
    $tb.Dispose()
    Save-Canvas $c (Join-Path $MapDir "map_ring.png")

    $c2 = New-Canvas 84 84; $g2 = $c2.G
    $rp1 = New-Object System.Drawing.Pen((C 235 196 42 42), 5.0)
    $rp2 = New-Object System.Drawing.Pen((C 220 156 26 26), 2.5)
    $g2.DrawArc($rp1, 10, 10, 64, 64, 15, 325)
    $g2.DrawArc($rp2, 13, 12, 58, 60, -10, 340)
    $rp1.Dispose(); $rp2.Dispose()
    Save-Canvas $c2 (Join-Path $MapDir "map_check.png")
}

# ==============================================================================
# 5. AUTHENTIC SLAY THE SPIRE CARD FRAMES, RARITY BEZELS, BANNERS & COST ORBS
# ==============================================================================

function New-CardPortraitCutout([string]$cutoutType) {
    $gp = New-Object System.Drawing.Drawing2D.GraphicsPath
    if ($cutoutType -eq "attack") {
        # Arched top, straight vertical sides, iconic Slay the Spire pointed V-chevron bottom
        $ptsTop = @((P 26 56), (P 72 51), (P 120 49), (P 168 51), (P 214 56))
        $gp.AddCurve($ptsTop, 0.45)
        $gp.AddLine((P 214 56), (P 214 160))
        $gp.AddLine((P 214 160), (P 120 185))
        $gp.AddLine((P 120 185), (P 26 160))
        $gp.CloseFigure()
    } elseif ($cutoutType -eq "power") {
        # Circular/elliptical medallion portrait window
        $gp.AddEllipse(36.0, 50.0, 168.0, 136.0)
    } else {
        # Skill / Status / Curse: gently arched top, softly rounded bottom corners
        $ptsTop = @((P 26 56), (P 72 51), (P 120 49), (P 168 51), (P 214 56))
        $gp.AddCurve($ptsTop, 0.45)
        $gp.AddLine((P 214 56), (P 214 160))
        $gp.AddArc(188.0, 152.0, 26.0, 26.0, 0, 90)
        $gp.AddLine((P 201 178), (P 39 178))
        $gp.AddArc(26.0, 152.0, 26.0, 26.0, 90, 90)
        $gp.CloseFigure()
    }
    return $gp
}

function Draw-CardFrame([string]$path, [string]$cutoutType, $topCol, $midCol, $botCol, $bevelLight, $bevelDark, $seedVal) {
    $c = New-Canvas 240 330; $g = $c.G

    # Outer soft drop shadow
    $shPath = RoundedPath 14 20 216 306 13
    $shBr = New-Object System.Drawing.SolidBrush((C 155 4 4 8))
    $g.FillPath($shBr, $shPath); $shBr.Dispose(); $shPath.Dispose()

    # Main painted card silhouette (x=12..228, y=16..322)
    $outer = RoundedPath 12 16 216 306 12
    $lg = New-Object System.Drawing.Drawing2D.LinearGradientBrush((RF 12 16 216 306), $topCol, $botCol, 90)
    $cb = New-Object System.Drawing.Drawing2D.ColorBlend
    $cb.Colors = @($topCol, $midCol, $botCol)
    $cb.Positions = @(0.0, 0.52, 1.0)
    $lg.InterpolationColors = $cb
    $g.FillPath($lg, $outer); $lg.Dispose()

    # Subtle hand-painted grain / texture streaks clipped to outer card
    $g.SetClip($outer)
    $rng = New-Object System.Random($seedVal)
    for ($i = 0; $i -lt 32; $i++) {
        $rx = $rng.Next(12, 228)
        $ry = $rng.Next(16, 322)
        $rw = $rng.Next(24, 90)
        $rh = $rng.Next(8, 28)
        $al = $rng.Next(8, 22)
        $isHl = ($rng.Next(0, 2) -eq 0)
        $b = New-Object System.Drawing.SolidBrush($(if ($isHl) { C $al 255 245 230 } else { C $al 10 8 12 }))
        $g.FillEllipse($b, $rx - $rw / 2, $ry - $rh / 2, $rw, $rh)
        $b.Dispose()
    }
    # Side 3D painted bevel strips
    $leftHl = New-Object System.Drawing.SolidBrush((C 42 255 245 225))
    $g.FillRectangle($leftHl, 12, 16, 7, 306); $leftHl.Dispose()
    $rightSh = New-Object System.Drawing.SolidBrush((C 72 8 6 10))
    $g.FillRectangle($rightSh, 220, 16, 8, 306); $rightSh.Dispose()
    $g.ResetClip()

    # Outer rim highlight + inner dark border
    $pRimOut = New-Object System.Drawing.Pen($bevelLight, 2.2); $g.DrawPath($pRimOut, $outer); $pRimOut.Dispose()
    $innerEdge = RoundedPath 16 20 208 298 10
    $pRimIn = New-Object System.Drawing.Pen($bevelDark, 2.4); $g.DrawPath($pRimIn, $innerEdge); $pRimIn.Dispose(); $innerEdge.Dispose()
    $outer.Dispose()

    # Corner beveled chamfers (top-left/right/bottom-left/right metallic accents)
    $chBr = New-Object System.Drawing.SolidBrush((C 110 255 240 215))
    $g.FillPolygon($chBr, @((P 15 32), (P 28 19), (P 33 19), (P 15 37)))
    $g.FillPolygon($chBr, @((P 225 32), (P 212 19), (P 207 19), (P 225 37)))
    $chBr.Dispose()

    # Aged charcoal-stone Description Recess (x=24..216, y=190..308)
    $descPath = RoundedPath 24 190 192 118 8
    $dGrad = New-Object System.Drawing.Drawing2D.LinearGradientBrush((RF 24 190 192 118), (C 255 46 43 42), (C 255 34 31 31), 90)
    $g.FillPath($dGrad, $descPath); $dGrad.Dispose()
    $g.SetClip($descPath)
    $topShadow = New-Object System.Drawing.Drawing2D.LinearGradientBrush((RF 24 190 192 22), (C 145 10 8 10), (C 0 10 8 10), 90)
    $g.FillRectangle($topShadow, 24, 190, 192, 22); $topShadow.Dispose()
    $g.ResetClip()
    $dPenOuter = New-Object System.Drawing.Pen((C 210 20 16 18), 2.2); $g.DrawPath($dPenOuter, $descPath); $dPenOuter.Dispose()
    $dPenInner = New-Object System.Drawing.Pen((C 75 180 165 145), 1.1); $g.DrawPath($dPenInner, $descPath); $dPenInner.Dispose()
    $descPath.Dispose()

    # Punch transparent cutout window for artwork (renders behind frameSprite_ at zOrder 1)
    $cutPath = New-CardPortraitCutout $cutoutType
    $prevMode = $g.CompositingMode
    $g.CompositingMode = [System.Drawing.Drawing2D.CompositingMode]::SourceCopy
    $transBr = New-Object System.Drawing.SolidBrush([System.Drawing.Color]::Transparent)
    $g.FillPath($transBr, $cutPath)
    $transBr.Dispose()
    $g.CompositingMode = $prevMode

    # Inner dark cast shadow right around portrait cutout edge
    $cutShadow = New-Object System.Drawing.Pen((C 185 8 6 10), 3.6)
    $cutShadow.LineJoin = [System.Drawing.Drawing2D.LineJoin]::Round
    $g.DrawPath($cutShadow, $cutPath)
    $cutShadow.Dispose()
    $cutPath.Dispose()

    Save-Canvas $c $path
}

# Ironclad frames
Draw-CardFrame (Join-Path $CardDir "card_frame_attack.png") "attack" (C 255 156 44 46) (C 255 124 30 34) (C 255 82 20 24) (C 220 208 92 84) (C 210 56 12 16) 101
Draw-CardFrame (Join-Path $CardDir "card_frame_skill.png")  "skill"  (C 255 156 44 46) (C 255 124 30 34) (C 255 82 20 24) (C 220 208 92 84) (C 210 56 12 16) 102
Draw-CardFrame (Join-Path $CardDir "card_frame_power.png")  "power"  (C 255 156 44 46) (C 255 124 30 34) (C 255 82 20 24) (C 220 208 92 84) (C 210 56 12 16) 103
# Silent frames
Draw-CardFrame (Join-Path $CardDir "card_frame_silent_attack.png") "attack" (C 255 76 128 54) (C 255 56 98 40) (C 255 34 62 24) (C 220 132 192 98) (C 210 20 42 16) 201
Draw-CardFrame (Join-Path $CardDir "card_frame_silent_skill.png")  "skill"  (C 255 76 128 54) (C 255 56 98 40) (C 255 34 62 24) (C 220 132 192 98) (C 210 20 42 16) 202
Draw-CardFrame (Join-Path $CardDir "card_frame_silent_power.png")  "power"  (C 255 76 128 54) (C 255 56 98 40) (C 255 34 62 24) (C 220 132 192 98) (C 210 20 42 16) 203
# Status & Curse frames
Draw-CardFrame (Join-Path $CardDir "card_frame_status.png") "skill" (C 255 104 108 118) (C 255 78 82 90) (C 255 50 53 60) (C 220 165 170 180) (C 210 34 36 42) 301
Draw-CardFrame (Join-Path $CardDir "card_frame_curse.png")  "skill" (C 255 62 44 76)   (C 255 44 30 56) (C 255 24 16 34) (C 215 112 86 140)  (C 220 16 10 22) 302

# Rarity Portrait Bezels + Centered Type Plaque (240x330)
function Draw-PortraitRim([string]$path, [string]$cutoutType, $rimTop, $rimMid, $rimBot, $rimEdge, $plaqueFill) {
    $c = New-Canvas 240 330; $g = $c.G
    $cut = New-CardPortraitCutout $cutoutType

    # Outer dark halo for crisp depth over frame
    $pShadow = New-Object System.Drawing.Pen((C 215 16 14 18), 9.5)
    $pShadow.LineJoin = [System.Drawing.Drawing2D.LineJoin]::Round
    $g.DrawPath($pShadow, $cut); $pShadow.Dispose()

    # Main metallic rim body using vertical gradient brush
    $rimBrush = New-Object System.Drawing.Drawing2D.LinearGradientBrush((RF 20 44 200 146), $rimTop, $rimBot, 90)
    $cb = New-Object System.Drawing.Drawing2D.ColorBlend
    $cb.Colors = @($rimTop, $rimMid, $rimBot)
    $cb.Positions = @(0.0, 0.48, 1.0)
    $rimBrush.InterpolationColors = $cb
    $pRim = New-Object System.Drawing.Pen($rimBrush, 6.2)
    $pRim.LineJoin = [System.Drawing.Drawing2D.LineJoin]::Round
    $g.DrawPath($pRim, $cut)
    $pRim.Dispose(); $rimBrush.Dispose()

    # Crisp specular highlight inner rim
    $pInnerHl = New-Object System.Drawing.Pen($rimEdge, 1.6)
    $pInnerHl.LineJoin = [System.Drawing.Drawing2D.LineJoin]::Round
    $g.DrawPath($pInnerHl, $cut); $pInnerHl.Dispose()
    $cut.Dispose()

    # Sculpted centered Type Plaque at (120, 184) -> x=81..159, y=173..195
    $plShadow = RoundedPath 82 175 78 22 7
    $shBr = New-Object System.Drawing.SolidBrush((C 160 8 8 10))
    $g.FillPath($shBr, $plShadow); $shBr.Dispose(); $plShadow.Dispose()

    $plPath = RoundedPath 81 173 78 22 7
    $plGrad = New-Object System.Drawing.Drawing2D.LinearGradientBrush((RF 81 173 78 22), $rimTop, $rimBot, 90)
    $g.FillPath($plGrad, $plPath); $plGrad.Dispose()
    $pPl = New-Object System.Drawing.Pen((C 225 22 20 24), 1.8); $g.DrawPath($pPl, $plPath); $pPl.Dispose()
    $plPath.Dispose()

    # Recessed dark center plate for sharp readable Chinese type label
    $plCore = RoundedPath 84 176 72 16 5
    $coreBr = New-Object System.Drawing.SolidBrush($plaqueFill)
    $g.FillPath($coreBr, $plCore); $coreBr.Dispose()
    $pCore = New-Object System.Drawing.Pen($rimEdge, 1.0); $g.DrawPath($pCore, $plCore); $pCore.Dispose()
    $plCore.Dispose()

    Save-Canvas $c $path
}

$rarities = @{
    common   = @{ Top = (C 255 212 214 218); Mid = (C 255 154 158 164); Bot = (C 255 98 102 108); Edge = (C 220 245 246 248); Plaque = (C 255 58 58 62) }
    uncommon = @{ Top = (C 255 176 238 250); Mid = (C 255 96 184 212);  Bot = (C 255 44 108 136);  Edge = (C 230 218 250 255); Plaque = (C 255 34 64 78) }
    rare     = @{ Top = (C 255 255 232 142); Mid = (C 255 226 174 58);  Bot = (C 255 150 98 22);   Edge = (C 235 255 246 192); Plaque = (C 255 68 50 20) }
}
foreach ($ct in @("attack", "skill", "power")) {
    foreach ($rk in $rarities.Keys) {
        $rv = $rarities[$rk]
        Draw-PortraitRim (Join-Path $CardDir "rim_${ct}_${rk}.png") $ct $rv.Top $rv.Mid $rv.Bot $rv.Edge $rv.Plaque
    }
}

# Winged Curved Scroll Title Banners (240x58)
function Draw-ScrollBanner([string]$path, $topC, $midC, $botC, $foldC, $rimC) {
    $c = New-Canvas 240 58; $g = $c.G

    # Left & right folded downward ribbon wings
    $leftWing = New-Object System.Drawing.Drawing2D.GraphicsPath
    $leftWing.AddLines(@((P 26 24), (P 12 31), (P 4 50), (P 18 45), (P 30 34)))
    $leftWing.CloseFigure()
    $rightWing = New-Object System.Drawing.Drawing2D.GraphicsPath
    $rightWing.AddLines(@((P 214 24), (P 228 31), (P 236 50), (P 222 45), (P 210 34)))
    $rightWing.CloseFigure()

    $foldBr = New-Object System.Drawing.SolidBrush($foldC)
    $foldPen = New-Object System.Drawing.Pen((C 210 20 18 22), 1.8)
    $g.FillPath($foldBr, $leftWing);  $g.DrawPath($foldPen, $leftWing)
    $g.FillPath($foldBr, $rightWing); $g.DrawPath($foldPen, $rightWing)
    $foldBr.Dispose(); $foldPen.Dispose(); $leftWing.Dispose(); $rightWing.Dispose()

    # Main gently arched scroll body spanning x=12..228
    $scroll = New-Object System.Drawing.Drawing2D.GraphicsPath
    $scroll.AddCurve(@((P 12 18), (P 68 10), (P 120 8), (P 172 10), (P 228 18)), 0.45)
    $scroll.AddLine((P 228 18), (P 224 44))
    $scroll.AddCurve(@((P 224 44), (P 170 36), (P 120 34), (P 70 36), (P 16 44)), 0.45)
    $scroll.CloseFigure()

    # Subtle drop shadow below scroll
    $shMtx = New-Object System.Drawing.Drawing2D.Matrix
    $shMtx.Translate(0, 4)
    $shPath = $scroll.Clone(); $shPath.Transform($shMtx); $shMtx.Dispose()
    $shBr = New-Object System.Drawing.SolidBrush((C 145 8 8 12))
    $g.FillPath($shBr, $shPath); $shBr.Dispose(); $shPath.Dispose()

    $lg = New-Object System.Drawing.Drawing2D.LinearGradientBrush((RF 12 8 216 38), $topC, $botC, 90)
    $cb = New-Object System.Drawing.Drawing2D.ColorBlend
    $cb.Colors = @($topC, $midC, $botC)
    $cb.Positions = @(0.0, 0.45, 1.0)
    $lg.InterpolationColors = $cb
    $g.FillPath($lg, $scroll); $lg.Dispose()

    # Top specular sheen along upper scroll curve
    $hlPen = New-Object System.Drawing.Pen((C 175 255 252 240), 1.6)
    $g.DrawCurve($hlPen, @((P 16 19), (P 70 12), (P 120 10), (P 170 12), (P 224 19)), 0.45)
    $hlPen.Dispose()

    $pScroll = New-Object System.Drawing.Pen($rimC, 2.2)
    $pScroll.LineJoin = [System.Drawing.Drawing2D.LineJoin]::Round
    $g.DrawPath($pScroll, $scroll); $pScroll.Dispose()
    $scroll.Dispose()

    Save-Canvas $c $path
}

Draw-ScrollBanner (Join-Path $CardDir "banner_common.png")   (C 255 212 214 218) (C 255 162 165 170) (C 255 112 115 120) (C 255 88 92 98)   (C 230 58 60 66)
Draw-ScrollBanner (Join-Path $CardDir "banner_uncommon.png") (C 255 174 236 248) (C 255 102 186 212) (C 255 52 118 144)  (C 255 38 86 108)  (C 230 28 68 88)
Draw-ScrollBanner (Join-Path $CardDir "banner_rare.png")     (C 255 255 234 138) (C 255 234 180 56)  (C 255 176 114 24)  (C 255 130 78 16)  (C 235 92 52 14)

# Sculpted Cost Orbs (62x62): Ironclad circular ember, Silent rounded triangular jade crystal, Unplayable crimson warning
& {
    # Ironclad fiery circular ember cost orb
    $c = New-Canvas 62 62; $g = $c.G
    $gp = New-Object System.Drawing.Drawing2D.GraphicsPath
    $gp.AddEllipse(2, 2, 58, 58)
    $pgb = New-Object System.Drawing.Drawing2D.PathGradientBrush($gp)
    $pgb.CenterColor = (C 210 255 150 40); $pgb.SurroundColors = @((C 0 255 150 40))
    $g.FillPath($pgb, $gp); $pgb.Dispose(); $gp.Dispose()

    $g.FillEllipse((New-Object System.Drawing.SolidBrush((C 255 82 22 18))), 5, 5, 52, 52)
    $lg = New-Object System.Drawing.Drawing2D.LinearGradientBrush((RF 9 9 44 44), (C 255 255 196 66), (C 255 212 88 22), 90)
    $g.FillEllipse($lg, 9, 9, 44, 44); $lg.Dispose()
    $swPen = New-Object System.Drawing.Pen((C 150 255 240 155), 3.0)
    $g.DrawArc($swPen, 12, 12, 38, 38, 200, 150); $swPen.Dispose()
    $pOut = New-Object System.Drawing.Pen((C 255 244 198 106), 2.4)
    $g.DrawEllipse($pOut, 7, 7, 48, 48); $pOut.Dispose()
    Save-Canvas $c (Join-Path $CardDir "cost_orb.png")

    # Silent rounded triangular emerald-jade talisman cost orb
    $c2 = New-Canvas 62 62; $g2 = $c2.G
    $triOuter = New-Object System.Drawing.Drawing2D.GraphicsPath
    $triOuter.AddClosedCurve(@((P 31 5), (P 55 21), (P 51 50), (P 11 50), (P 7 21)), 0.35)
    $shBr2 = New-Object System.Drawing.SolidBrush((C 165 8 24 14))
    $g2.FillPath($shBr2, $triOuter); $shBr2.Dispose()

    $triInner = New-Object System.Drawing.Drawing2D.GraphicsPath
    $triInner.AddClosedCurve(@((P 31 8), (P 52 23), (P 48 47), (P 14 47), (P 10 23)), 0.35)
    $lg2 = New-Object System.Drawing.Drawing2D.LinearGradientBrush((RF 8 8 46 42), (C 255 96 244 162), (C 255 24 114 68), 90)
    $g2.FillPath($lg2, $triInner); $lg2.Dispose()

    $g2.SetClip($triInner)
    $coreG = New-Object System.Drawing.SolidBrush((C 135 160 255 206))
    $g2.FillEllipse($coreG, 18, 13, 26, 18); $coreG.Dispose()
    $g2.ResetClip()

    $pTri = New-Object System.Drawing.Pen((C 255 178 246 196), 2.6)
    $g2.DrawPath($pTri, $triOuter); $pTri.Dispose()
    $pTri2 = New-Object System.Drawing.Pen((C 200 22 68 38), 1.8)
    $g2.DrawPath($pTri2, $triInner); $pTri2.Dispose()
    $triOuter.Dispose(); $triInner.Dispose()
    Save-Canvas $c2 (Join-Path $CardDir "cost_orb_silent.png")

    # Unplayable Crimson Cost Orb
    $c3 = New-Canvas 62 62; $g3 = $c3.G
    $gp3 = New-Object System.Drawing.Drawing2D.GraphicsPath
    $gp3.AddEllipse(2, 2, 58, 58)
    $pgb3 = New-Object System.Drawing.Drawing2D.PathGradientBrush($gp3)
    $pgb3.CenterColor = (C 210 255 48 48); $pgb3.SurroundColors = @((C 0 255 48 48))
    $g3.FillPath($pgb3, $gp3); $pgb3.Dispose(); $gp3.Dispose()
    $lg3 = New-Object System.Drawing.Drawing2D.LinearGradientBrush((RF 8 8 46 46), (C 255 102 28 32), (C 255 46 12 16), 90)
    $g3.FillEllipse($lg3, 8, 8, 46, 46); $lg3.Dispose()
    $p3 = New-Object System.Drawing.Pen((C 255 245 78 78), 3.0)
    $g3.DrawEllipse($p3, 8, 8, 46, 46); $p3.Dispose()
    Save-Canvas $c3 (Join-Path $CardDir "cost_orb_unplayable.png")
}

# Soft feathered white Card Glow (264x354)
& {
    $c = New-Canvas 264 354; $g = $c.G
    for ($i = 7; $i -ge 1; $i--) {
        $pad = $i * 2.2
        $gp = RoundedPath (24 - $pad) (28 - $pad) (216 + $pad * 2) (306 + $pad * 2) (12 + $pad * 0.8)
        $alpha = [int](185 / ($i * 0.85 + 1.0))
        $pen = New-Object System.Drawing.Pen((C $alpha 255 255 255), 3.6)
        $g.DrawPath($pen, $gp); $pen.Dispose(); $gp.Dispose()
    }
    Save-Canvas $c (Join-Path $CardDir "card_glow.png")
}

# ==============================================================================
# 6. MULTI-LAYER ROTATING COMBAT ENERGY ORBS & TITLE DIVIDER
# ==============================================================================
& {
    # White soft aura for tintable energyGlow_ (132x132)
    $cg = New-Canvas 132 132; $gg = $cg.G
    $gpg = New-Object System.Drawing.Drawing2D.GraphicsPath
    $gpg.AddEllipse(4, 4, 124, 124)
    $pgbg = New-Object System.Drawing.Drawing2D.PathGradientBrush($gpg)
    $pgbg.CenterColor = (C 235 255 255 255); $pgbg.SurroundColors = @((C 0 255 255 255))
    $gg.FillPath($pgbg, $gpg); $pgbg.Dispose(); $gpg.Dispose()
    Save-Canvas $cg (Join-Path $UiDir "energy_orb_glow.png")
}

function Draw-EnergyOrbLayers([string]$prefix, $bgTop, $bgBot, $swirlA, $swirlB, $bezelHi, $bezelLo) {
    # Layer 1: bg (112x112)
    $cb = New-Canvas 112 112; $gb = $cb.G
    $lg = New-Object System.Drawing.Drawing2D.LinearGradientBrush((RF 12 12 88 88), $bgTop, $bgBot, 135)
    $gb.FillEllipse($lg, 12, 12, 88, 88); $lg.Dispose()
    $gpIn = New-Object System.Drawing.Drawing2D.GraphicsPath; $gpIn.AddEllipse(18, 18, 76, 76)
    $pgIn = New-Object System.Drawing.Drawing2D.PathGradientBrush($gpIn)
    $pgIn.CenterColor = (C 165 255 245 215); $pgIn.SurroundColors = @((C 0 $bgBot.R $bgBot.G $bgBot.B))
    $gb.FillPath($pgIn, $gpIn); $pgIn.Dispose(); $gpIn.Dispose()
    Save-Canvas $cb (Join-Path $UiDir "${prefix}_bg.png")

    # Layer 2: rotating nebula swirl (112x112, clipped strictly inside orb radius!)
    $cs = New-Canvas 112 112; $gs = $cs.G
    $clipP = New-Object System.Drawing.Drawing2D.GraphicsPath; $clipP.AddEllipse(14, 14, 84, 84)
    $gs.SetClip($clipP)
    $pS1 = New-Object System.Drawing.Pen($swirlA, 11.0); $pS1.StartCap = [System.Drawing.Drawing2D.LineCap]::Round; $pS1.EndCap = [System.Drawing.Drawing2D.LineCap]::Round
    $gs.DrawArc($pS1, 18, 22, 76, 68, 10, 155)
    $gs.DrawArc($pS1, 22, 18, 68, 76, 195, 140)
    $pS1.Dispose()
    $pS2 = New-Object System.Drawing.Pen($swirlB, 6.0); $pS2.StartCap = [System.Drawing.Drawing2D.LineCap]::Round; $pS2.EndCap = [System.Drawing.Drawing2D.LineCap]::Round
    $gs.DrawArc($pS2, 26, 26, 60, 60, 45, 120)
    $gs.DrawArc($pS2, 26, 26, 60, 60, 225, 115)
    $pS2.Dispose()
    $gs.ResetClip(); $clipP.Dispose()
    Save-Canvas $cs (Join-Path $UiDir "${prefix}_swirl.png")

    # Layer 3: sculpted filigree bezel ring + specular dome glint (112x112)
    $cr = New-Canvas 112 112; $gr = $cr.G
    $pSh = New-Object System.Drawing.Pen((C 185 16 12 14), 10.5); $gr.DrawEllipse($pSh, 11, 11, 90, 90); $pSh.Dispose()
    $rBrush = New-Object System.Drawing.Drawing2D.LinearGradientBrush((RF 8 8 96 96), $bezelHi, $bezelLo, 120)
    $pBez = New-Object System.Drawing.Pen($rBrush, 6.8); $gr.DrawEllipse($pBez, 11, 11, 90, 90); $pBez.Dispose(); $rBrush.Dispose()
    $pIn = New-Object System.Drawing.Pen((C 210 255 245 205), 1.6); $gr.DrawEllipse($pIn, 14, 14, 84, 84); $pIn.Dispose()

    # 8 filigree rivets/ornaments around bezel
    $rvBr = New-Object System.Drawing.SolidBrush($bezelHi)
    for ($k = 0; $k -lt 8; $k++) {
        $ang = $k * [Math]::PI / 4.0
        $cx = 56.0 + [Math]::Cos($ang) * 45.0
        $cy = 56.0 + [Math]::Sin($ang) * 45.0
        $sz = if ($k % 2 -eq 0) { 4.2 } else { 2.8 }
        $gr.FillPolygon($rvBr, @((P $cx ($cy - $sz)), (P ($cx + $sz) $cy), (P $cx ($cy + $sz)), (P ($cx - $sz) $cy)))
    }
    $rvBr.Dispose()

    # Glass dome top highlight
    $hl = New-Object System.Drawing.SolidBrush((C 78 255 255 255))
    $gr.FillEllipse($hl, 28, 19, 44, 18); $hl.Dispose()
    Save-Canvas $cr (Join-Path $UiDir "${prefix}_ring.png")
}

Draw-EnergyOrbLayers "energy_orb_ironclad" (C 255 245 142 42) (C 255 142 36 18) (C 190 255 186 58) (C 210 255 236 140) (C 255 242 204 112) (C 255 128 74 30)
Draw-EnergyOrbLayers "energy_orb_silent"   (C 255 98 232 152) (C 255 18 92 58)  (C 190 120 255 182) (C 210 206 255 224) (C 255 186 242 204) (C 255 58 118 86)

# Fallback single-layer energy orbs (upgraded look)
function Draw-Orb([string]$path, [int]$size, $glowC, $topC, $botC, $rimC) {
    $c = New-Canvas $size $size; $g = $c.G
    $gp = New-Object System.Drawing.Drawing2D.GraphicsPath
    $gp.AddEllipse(1, 1, $size - 2, $size - 2)
    $pgb = New-Object System.Drawing.Drawing2D.PathGradientBrush($gp)
    $pgb.CenterColor = $glowC; $pgb.SurroundColors = @((C 0 $glowC.R $glowC.G $glowC.B))
    $g.FillPath($pgb, $gp); $pgb.Dispose(); $gp.Dispose()
    $m = [Math]::Max(5, [int]($size * 0.11))
    $d = $size - 2 * $m
    $lg = New-Object System.Drawing.Drawing2D.LinearGradientBrush((RF $m $m $d $d), $topC, $botC, 90)
    $g.FillEllipse($lg, $m, $m, $d, $d); $lg.Dispose()
    $hl = New-Object System.Drawing.SolidBrush((C 88 255 255 255))
    $g.FillEllipse($hl, ($m + $d * 0.22), ($m + $d * 0.12), ($d * 0.48), ($d * 0.26)); $hl.Dispose()
    $p = New-Object System.Drawing.Pen($rimC, [Math]::Max(2.5, $size * 0.055))
    $g.DrawEllipse($p, $m, $m, $d, $d); $p.Dispose()
    Save-Canvas $c $path
}
Draw-Orb (Join-Path $UiDir "energy_orb.png") 112 (C 210 255 128 36) (C 255 248 168 62) (C 255 178 48 18) (C 255 255 224 140)
Draw-Orb (Join-Path $UiDir "energy_orb_silent.png") 112 (C 210 56 225 142) (C 255 112 238 164) (C 255 22 108 68) (C 255 196 250 218)

# Fallback sculpted shield ONLY if original Fandom ui_block.png was not fetched
$uiBlockPath = Join-Path $UiDir "ui_block.png"
if (-not (Test-Path $uiBlockPath)) {
    $c = New-Canvas 48 52; $g = $c.G
    $sh = @((P 24 4), (P 44 12), (P 41 33), (P 24 48), (P 7 33), (P 4 12))
    $lg = New-Object System.Drawing.Drawing2D.LinearGradientBrush((RF 4 4 40 44), (C 255 104 196 248), (C 255 34 94 176), 90)
    $g.FillPolygon($lg, $sh); $lg.Dispose()
    $p = New-Object System.Drawing.Pen((C 255 220 242 255), 3.0); $p.LineJoin = [System.Drawing.Drawing2D.LineJoin]::Round
    $g.DrawPolygon($p, $sh); $p.Dispose()
    Save-Canvas $c $uiBlockPath
}

# Title ornate horizontal divider (560 x 36)
& {
    $c = New-Canvas 560 36; $g = $c.G
    $leftBlade = @((P 20 18), (P 262 15), (P 268 18), (P 262 21))
    $rightBlade = @((P 540 18), (P 298 15), (P 292 18), (P 298 21))
    $b1 = New-Object System.Drawing.Drawing2D.LinearGradientBrush((RF 20 15 248 6), (C 0 218 178 88), (C 240 246 206 98), 0)
    $b2 = New-Object System.Drawing.Drawing2D.LinearGradientBrush((RF 292 15 248 6), (C 240 246 206 98), (C 0 218 178 88), 0)
    $g.FillPolygon($b1, $leftBlade); $g.FillPolygon($b2, $rightBlade)
    $b1.Dispose(); $b2.Dispose()

    $gem = @((P 280 5), (P 293 18), (P 280 31), (P 267 18))
    $gBr = New-Object System.Drawing.SolidBrush((C 255 246 206 98))
    $g.FillPolygon($gBr, $gem); $gBr.Dispose()
    $pGem = New-Object System.Drawing.Pen((C 255 255 244 196), 1.6); $g.DrawPolygon($pGem, $gem); $pGem.Dispose()
    $gemIn = @((P 280 10), (P 288 18), (P 280 26), (P 272 18))
    $iBr = New-Object System.Drawing.SolidBrush((C 255 255 246 196))
    $g.FillPolygon($iBr, $gemIn); $iBr.Dispose()
    Save-Canvas $c (Join-Path $UiDir "title_divider.png")
}

# ==============================================================================
# 7. PAINTERLY GOTHIC SPIRE TITLE BACKGROUND (1280 x 720)
# ==============================================================================
& {
    $c = New-Canvas 1280 720; $g = $c.G
    $rng = New-Object System.Random(7788)

    # Twilight indigo-slate sky gradient with faint horizon haze
    $sky = New-Object System.Drawing.Drawing2D.LinearGradientBrush((RF 0 0 1280 720), (C 255 11 14 28), (C 255 24 22 38), 90)
    $cb = New-Object System.Drawing.Drawing2D.ColorBlend
    $cb.Colors = @((C 255 10 13 26), (C 255 19 25 44), (C 255 34 32 54), (C 255 46 31 44), (C 255 18 15 24))
    $cb.Positions = @(0.0, 0.35, 0.65, 0.85, 1.0)
    $sky.InterpolationColors = $cb
    $g.FillRectangle($sky, 0, 0, 1280, 720); $sky.Dispose()

    # Soft pale moonlit halo in upper right-center
    $moonHaloPath = New-Object System.Drawing.Drawing2D.GraphicsPath
    $moonHaloPath.AddEllipse(660, -20, 440, 440)
    $mhb = New-Object System.Drawing.Drawing2D.PathGradientBrush($moonHaloPath)
    $mhb.CenterColor = (C 82 145 178 228); $mhb.SurroundColors = @((C 0 30 40 70))
    $g.FillPath($mhb, $moonHaloPath); $mhb.Dispose(); $moonHaloPath.Dispose()

    # Luminous moon partially veiled by mist (clean Exclude crescent or soft full moon halo)
    $moonDisc = New-Object System.Drawing.SolidBrush((C 195 224 238 250))
    $g.FillEllipse($moonDisc, 842, 128, 66, 66); $moonDisc.Dispose()
    $moonMist = New-Object System.Drawing.Drawing2D.GraphicsPath
    $moonMist.AddEllipse(816, 114, 118, 94)
    $mmb = New-Object System.Drawing.Drawing2D.PathGradientBrush($moonMist)
    $mmb.CenterColor = (C 72 225 236 252); $mmb.SurroundColors = @((C 0 140 168 210))
    $g.FillPath($mmb, $moonMist); $mmb.Dispose(); $moonMist.Dispose()

    # Stars in upper sky
    for ($s = 0; $s -lt 95; $s++) {
        $sx = $rng.Next(20, 1260); $sy = $rng.Next(12, 390)
        $sal = $rng.Next(45, 175)
        $sr = if ($rng.Next(0, 6) -eq 0) { 2.0 } else { 1.1 }
        $sb = New-Object System.Drawing.SolidBrush((C $sal 220 230 250))
        $g.FillEllipse($sb, $sx, $sy, $sr, $sr); $sb.Dispose()
    }

    # Volumetric storm cloud banks around Spire
    for ($cl = 0; $cl -lt 48; $cl++) {
        $cx = $rng.Next(120, 1180); $cy = $rng.Next(60, 460)
        $cw = $rng.Next(150, 380); $ch = $rng.Next(50, 130)
        $cp = New-Object System.Drawing.Drawing2D.GraphicsPath
        $cp.AddEllipse($cx - $cw / 2, $cy - $ch / 2, $cw, $ch)
        $cgb = New-Object System.Drawing.Drawing2D.PathGradientBrush($cp)
        $isWarm = ($cy -gt 300 -and $cx -gt 360 -and $cx -lt 780)
        $colC = if ($isWarm) { C 26 112 72 86 } else { C 30 68 82 118 }
        $cgb.CenterColor = $colC; $cgb.SurroundColors = @((C 0 $colC.R $colC.G $colC.B))
        $g.FillPath($cgb, $cp); $cgb.Dispose(); $cp.Dispose()
    }

    # Distant misty mountain ridge
    $farMtn = @(
        (P 0 720), (P 0 510), (P 120 460), (P 260 495), (P 390 420), (P 520 470),
        (P 660 430), (P 820 480), (P 980 410), (P 1130 465), (P 1280 440), (P 1280 720)
    )
    $fmBr = New-Object System.Drawing.SolidBrush((C 235 19 22 36))
    $g.FillPolygon($fmBr, $farMtn); $fmBr.Dispose()

    # Colossal Terraced Gothic Spire ascending at x = 570 (so left menu and right hero showcase stay crisp)
    $sxC = 575.0
    $spirePoly = @(
        (P ($sxC - 115) 720), (P ($sxC - 86) 535), (P ($sxC - 98) 528), (P ($sxC - 74) 412),
        (P ($sxC - 84) 405), (P ($sxC - 58) 292), (P ($sxC - 66) 286), (P ($sxC - 40) 178),
        (P ($sxC - 46) 172), (P ($sxC - 18) 84), (P $sxC 24),
        (P ($sxC + 18) 84), (P ($sxC + 46) 172), (P ($sxC + 40) 178),
        (P ($sxC + 66) 286), (P ($sxC + 58) 292), (P ($sxC + 84) 405),
        (P ($sxC + 74) 412), (P ($sxC + 98) 528), (P ($sxC + 86) 535), (P ($sxC + 115) 720)
    )
    $spireLg = New-Object System.Drawing.Drawing2D.LinearGradientBrush((RF ($sxC - 115) 24 230 696), (C 255 34 38 56), (C 255 15 16 24), 0)
    $g.FillPolygon($spireLg, $spirePoly); $spireLg.Dispose()

    # Moonlit rim edge highlight on right flank of Spire
    $spRim = New-Object System.Drawing.Pen((C 155 155 186 226), 2.2)
    for ($idx = 10; $idx -lt ($spirePoly.Length - 1); $idx++) {
        $g.DrawLine($spRim, $spirePoly[$idx], $spirePoly[$idx + 1])
    }
    $spRim.Dispose()

    # Ancient glowing amber-crimson gothic fissures & spire windows
    $tierYs = @(145, 225, 330, 445, 560)
    foreach ($ty in $tierYs) {
        $gw = New-Object System.Drawing.Drawing2D.GraphicsPath
        $gw.AddEllipse(($sxC - 26), ($ty - 24), 52, 62)
        $gwb = New-Object System.Drawing.Drawing2D.PathGradientBrush($gw)
        $gwb.CenterColor = (C 165 245 148 56); $gwb.SurroundColors = @((C 0 200 72 28))
        $g.FillPath($gwb, $gw); $gwb.Dispose(); $gw.Dispose()

        $win = @((P $sxC ($ty - 14)), (P ($sxC + 6) $ty), (P $sxC ($ty + 18)), (P ($sxC - 6) $ty))
        $wbr = New-Object System.Drawing.SolidBrush((C 235 255 204 112))
        $g.FillPolygon($wbr, $win); $wbr.Dispose()
    }
    # Vertical energy fissure up Spire core
    $fisPen = New-Object System.Drawing.Pen((C 125 245 124 54), 2.0)
    $g.DrawLine($fisPen, $sxC, 65, $sxC, 640); $fisPen.Dispose()

    # Mid-ground swirling mist veil hiding base of Spire
    for ($m = 0; $m -lt 26; $m++) {
        $mx = $rng.Next(240, 1020); $my = $rng.Next(490, 670)
        $mw = $rng.Next(180, 380); $mh = $rng.Next(36, 90)
        $mp = New-Object System.Drawing.Drawing2D.GraphicsPath
        $mp.AddEllipse($mx - $mw / 2, $my - $mh / 2, $mw, $mh)
        $mgb = New-Object System.Drawing.Drawing2D.PathGradientBrush($mp)
        $mgb.CenterColor = (C 28 118 134 172); $mgb.SurroundColors = @((C 0 118 134 172))
        $g.FillPath($mgb, $mp); $mgb.Dispose(); $mp.Dispose()
    }

    # Warm flickering campfire amber glow below Spire base
    $firePath = New-Object System.Drawing.Drawing2D.GraphicsPath
    $firePath.AddEllipse(420, 560, 440, 260)
    $fgb = New-Object System.Drawing.Drawing2D.PathGradientBrush($firePath)
    $fgb.CenterColor = (C 85 235 112 36); $fgb.SurroundColors = @((C 0 180 58 18))
    $g.FillPath($fgb, $firePath); $fgb.Dispose(); $firePath.Dispose()

    # Foreground dark jagged crags & ruined pillars
    $fgCrag = @(
        (P 0 720), (P 0 568), (P 95 595), (P 215 628), (P 380 658), (P 575 680),
        (P 765 654), (P 940 622), (P 1095 578), (P 1280 545), (P 1280 720)
    )
    $fgBr = New-Object System.Drawing.SolidBrush((C 255 9 10 16))
    $g.FillPolygon($fgBr, $fgCrag); $fgBr.Dispose()

    # Subtle ambient rising embers baked delicately near lower glow
    for ($e = 0; $e -lt 36; $e++) {
        $ex = $rng.Next(320, 960); $ey = $rng.Next(410, 705)
        $es = $rng.Next(2, 5)
        $ep = New-Object System.Drawing.Drawing2D.GraphicsPath
        $ep.AddEllipse($ex - $es * 2, $ey - $es * 2, $es * 4, $es * 4)
        $egb = New-Object System.Drawing.Drawing2D.PathGradientBrush($ep)
        $egb.CenterColor = (C 185 255 186 78); $egb.SurroundColors = @((C 0 255 120 30))
        $g.FillPath($egb, $ep); $egb.Dispose(); $ep.Dispose()
    }

    # Atmospheric edge vignette so left menu and right hero showcase pop clearly
    $leftVig = New-Object System.Drawing.Drawing2D.LinearGradientBrush((RF 0 0 430 720), (C 175 6 7 12), (C 0 6 7 12), 0)
    $g.FillRectangle($leftVig, 0, 0, 430, 720); $leftVig.Dispose()
    $topVig = New-Object System.Drawing.Drawing2D.LinearGradientBrush((RF 0 0 1280 140), (C 135 6 7 12), (C 0 6 7 12), 90)
    $g.FillRectangle($topVig, 0, 0, 1280, 140); $topVig.Dispose()

    Save-Canvas $c (Join-Path $BgDir "bg_title.png")
}

# ==============================================================================
# 8. 2X SUPERSAMPLED SCULPTED HP BAR ASSETS (displayed at 0.5x scale)
# ==============================================================================
& {
    # 1) Recessed obsidian capsule trough + outer drop shadow: hp_bar_bg.png (360 x 52)
    $c = New-Canvas 360 52; $g = $c.G
    $shPath = RoundedPath 13 11 334 34 15
    $shBr = New-Object System.Drawing.SolidBrush((C 175 4 4 8))
    $g.FillPath($shBr, $shPath); $shBr.Dispose(); $shPath.Dispose()

    $troughPath = RoundedPath 16 10 328 32 14
    $tBg = New-Object System.Drawing.Drawing2D.LinearGradientBrush((RF 16 10 328 32), (C 255 18 16 20), (C 255 34 30 34), 90)
    $g.FillPath($tBg, $troughPath); $tBg.Dispose()

    $g.SetClip($troughPath)
    $topInSh = New-Object System.Drawing.Drawing2D.LinearGradientBrush((RF 16 10 328 12), (C 165 4 4 8), (C 0 4 4 8), 90)
    $g.FillRectangle($topInSh, 16, 10, 328, 12); $topInSh.Dispose()
    $g.ResetClip()
    $troughPath.Dispose()
    Save-Canvas $c (Join-Path $UiDir "hp_bar_bg.png")

    # Helper for inner fill bars: 328 x 32 exact inner size (0..100% maps 1:1 in ProgressTimer)
    function Draw-HpFill([string]$outPath, $c0, $c1, $c2, $c3, $glossCol) {
        $cf = New-Canvas 328 32; $gf = $cf.G
        $pill = RoundedPath 0 0 328 32 14
        $gf.SetClip($pill)
        $lg = New-Object System.Drawing.Drawing2D.LinearGradientBrush((RF 0 0 328 32), $c0, $c3, 90)
        $cb = New-Object System.Drawing.Drawing2D.ColorBlend
        $cb.Colors = @($c0, $c1, $c2, $c3)
        $cb.Positions = @(0.0, 0.25, 0.62, 1.0)
        $lg.InterpolationColors = $cb
        $gf.FillRectangle($lg, 0, 0, 328, 32); $lg.Dispose()

        # Glossy upper highlight band
        $gl = New-Object System.Drawing.Drawing2D.LinearGradientBrush((RF 0 1 328 9), $glossCol, (C 0 255 255 255), 90)
        $gf.FillRectangle($gl, 2, 1, 324, 9); $gl.Dispose()

        # Subtle bottom rim reflected glow
        $botGl = New-Object System.Drawing.SolidBrush((C 42 255 215 195))
        $gf.FillRectangle($botGl, 2, 27, 324, 3); $botGl.Dispose()

        # Delicate diagonal sheen streaks
        $shPen = New-Object System.Drawing.Pen((C 18 255 255 255), 8.0)
        for ($sx = -20; $sx -lt 360; $sx += 36) {
            $gf.DrawLine($shPen, $sx, 34, $sx + 18, -2)
        }
        $shPen.Dispose()

        $gf.ResetClip()
        $pill.Dispose()
        Save-Canvas $cf $outPath
    }

    # 2) Ruby crimson HP fill: hp_bar_fill.png (328 x 32)
    Draw-HpFill (Join-Path $UiDir "hp_bar_fill.png") `
        (C 255 246 106 104) (C 255 222 45 50) (C 255 178 27 34) (C 255 110 12 18) (C 120 255 228 224)

    # 3) Luminous warm white-gold trailing damage ghost bar: hp_bar_ghost.png (328 x 32)
    Draw-HpFill (Join-Path $UiDir "hp_bar_ghost.png") `
        (C 255 255 242 184) (C 255 246 184 62) (C 255 220 144 36) (C 255 176 96 20) (C 145 255 255 245)

    # Helper for sculpted metallic bezel frames with transparent pill window cutout
    function Draw-HpFrame([string]$outPath, [bool]$isBlock) {
        $cb = New-Canvas 360 52; $gb = $cb.G

        if ($isBlock) {
            # Soft outer cyan aura
            for ($k = 4; $k -ge 1; $k--) {
                $auraP = RoundedPath (15 - $k * 1.8) (9 - $k * 1.4) (330 + $k * 3.6) (34 + $k * 2.8) (15 + $k)
                $ap = New-Object System.Drawing.Pen((C (22 + (4 - $k) * 18) 88 216 255), 2.5)
                $gb.DrawPath($ap, $auraP); $ap.Dispose(); $auraP.Dispose()
            }
        }

        $outerPath = RoundedPath 13 7 334 38 16
        $rimGrad = if ($isBlock) {
            New-Object System.Drawing.Drawing2D.LinearGradientBrush((RF 13 7 334 38), (C 255 184 242 255), (C 255 31 110 166), 90)
        } else {
            New-Object System.Drawing.Drawing2D.LinearGradientBrush((RF 13 7 334 38), (C 255 206 186 154), (C 255 78 66 56), 90)
        }
        $gb.FillPath($rimGrad, $outerPath); $rimGrad.Dispose()

        # Crisp dark outer stroke + subtle upper highlight edge
        $outPen = New-Object System.Drawing.Pen($(if ($isBlock) { C 235 18 52 86 } else { C 235 16 14 18 }), 2.4)
        $gb.DrawPath($outPen, $outerPath); $outPen.Dispose()
        $outerPath.Dispose()

        $hiPen = New-Object System.Drawing.Pen($(if ($isBlock) { C 200 232 252 255 } else { C 185 248 232 198 }), 1.5)
        $gb.DrawLine($hiPen, 28, 9, 332, 9); $hiPen.Dispose()

        # Left and right metallic end-cap rivets/accents
        $rvBr = New-Object System.Drawing.SolidBrush($(if ($isBlock) { C 245 210 248 255 } else { C 235 228 206 168 }))
        foreach ($rx in @(17.5, 342.5)) {
            $gb.FillPolygon($rvBr, @((P $rx 21), (P ($rx + 3.8) 26), (P $rx 31), (P ($rx - 3.8) 26)))
        }
        $rvBr.Dispose()

        # Punch crisp transparent pill cutout matching 328x32 fill area (inset 2px around 16..344, 10..42 -> 18..342, 12..40)
        $winPath = RoundedPath 17 11 326 30 13
        $prevMode = $gb.CompositingMode
        $gb.CompositingMode = [System.Drawing.Drawing2D.CompositingMode]::SourceCopy
        $tBr = New-Object System.Drawing.SolidBrush([System.Drawing.Color]::Transparent)
        $gb.FillPath($tBr, $winPath); $tBr.Dispose()
        $gb.CompositingMode = $prevMode

        # Inner bevel rim hugging cutout
        $inRimPen = New-Object System.Drawing.Pen($(if ($isBlock) { C 230 140 232 255 } else { C 210 24 20 22 }), 2.0)
        $gb.DrawPath($inRimPen, $winPath); $inRimPen.Dispose()
        $winPath.Dispose()

        Save-Canvas $cb $outPath
    }

    Draw-HpFrame (Join-Path $UiDir "hp_bar_frame.png") $false
    Draw-HpFrame (Join-Path $UiDir "hp_bar_frame_block.png") $true
}

Write-Output "Polished Slay the Spire UI assets generated cleanly."
