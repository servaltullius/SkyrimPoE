[CmdletBinding(SupportsShouldProcess)]
param(
    [Parameter(Mandatory = $true)]
    [ValidateSet("arm", "disarm", "status", "report")]
    [string]$Action,

    [string]$Save = "",
    [string]$TempSave = "SkyrimPoE_autotest",
    [bool]$Quit = $true,
    [ValidateRange(30, 7200)]
    [int]$TimeoutSec,
    # 조사용 단축 실행. h27이면 기준 세이브를 불러온 뒤 경로 탐침(H26·H27)만 돈다.
    # es이면 적 ES 표시 시험(ES1~ES5, 결정 185)만 돈다.
    # save이면 콘텐츠 검사와 코세이브 왕복(S0~S5)만 돈다.
    # cleanup이면 PoE1 세이브 정리와 출력 슬롯 재로드만 돈다.
    # gems이면 세대별 Spark 손 시전(세대 1은 거부 셋·저장 재로드 포함)만 돈다.
    # firstinstall이면 모드 기록 없는 세이브의 세대 1 최초 설치와 저장 재로드만 돈다.
    # newgame이면 메인 메뉴의 StartNewGame 콜백으로 세대 1 새 게임에 들어가(캐릭터 생성 창은 사람이 마침) 패널을 처음 열 때의 시작 지급·저장 재로드를 돈다(-Save 금지, -OutSave 필수).
    # dev10은 1.0 개발판 새 게임에서 시작 젬 선택·활 발사·저장 재로드를 시험한다(-OutSave dev10_<숫자> 필수, 기본 1800초).
    # showcase는 새 게임으로 들어가 야외에서 스킬 연출을 차례로 보여 주고 끝낸다(-OutSave 필수, 저장은 -Scenes gems만 하며 빈 슬롯이어야 함, 기본 1200초).
    # -Scenes popular는 새 스킬 장면만, conditions는 조건이 맞을 때 달라지는 장면만 돈다(둘 다 gems의 일부). eviscerate는 내장 적출의 연타만 되풀이해 어쩌다 한 번 나가지 않는 것을 잡는다. impacts는 맞은 적의 반응만 짧게 본다. skill은 -Gem으로 고른 젬 하나만 여러 조건에서 본다.
    # preserve이면 -PreserveSaves 목록을 차례로 불러와 보존 판정·무정리·무지급·<stem>_out 저장을 돈다(-Save 금지).
    # gen1gate이면 세대 1 게이트(C5)·세대 0 양성 대조를 돈다(-Save 필수, 세대 1 패키지는 -OutSave 필수·세대 0 패키지는 -OutSave 금지).
    # spells이면 세대 1 주문 6종 시전·주문 보조 14종·미가공 보조 젬 새기기(P4b-2, SP·SPS·SPR)와 저장 재로드를 돈다(-Save 필수, 세대 1 패키지).
    # melee이면 원본 무기 공격(MCO)의 시작·적중 신호 탐침(P4b-4 R0)을 돈다(-Save 필수, 세대 1 패키지, 저장 안 함).
    # bow이면 발사·적중 탐침(BW0~BW7), 활 보조·젬·전령(BW8~BW20), 비용·방관자(BW21~BW23), 마법부여 석궁(BW24)을 돈다.
    # passive는 p4b_save에서 2묶음과 1묶음을 차례로 시험한다. passive2와 passive3은 각 묶음을 시험한다.
    # gems2는 p4b_save에서 새 젬 7종을 시험한다.
    # map이면 세대 1 지도·부활·결투장을 시험한다(-Save p4b_save, R0 회차는 -OutSave 또는 <TempSave>_final에만 저장).
    # items이면 세대 1 처치 드롭·바닥 드롭 회수·토큰 감정·장비 수치와 요구치·근접 피해 관찰·장비 방어도 철의 수호·ITEM v3 저장 재로드(P5-2, IT0~IT7)를 돈다(-Save 필수, 세대 1 패키지, 출력은 -OutSave 또는 <TempSave>_final).
    # 기존 위치 인자 호출(다섯 번째가 TimeoutSec)이 깨지지 않게 맨 뒤에 둔다.
    # grid는 세대 1 입력에서 가짜 Grid 호스트로 툴팁·배지·놓기 거래와 원복을 확인한다.
    # tooltip은 지정한 -Save에서 세대 1 툴팁을 실제 선택해 검사하고 저장하지 않습니다.
    # tooltipprobe는 SkyUI 인벤토리와 상자 양쪽을 기록하고 진단 시험물을 저장한다(세대 1, -Save와 -OutSave 필수).
    # namesprobe-write는 N0 시험물을 별도 슬롯에 저장하고, namesprobe-verify는 그 슬롯을 불러 검증한다.
    # names는 세대 1 이름 부여·갱신·안전 제거를 검사하고 저장하지 않는다(-Save 필수).
    # names-showcase-write는 names-trade 장면을 모두 통과한 뒤 그 상태를 -OutSave 슬롯에 저장한다(NT7 사용자 화면 확인용, p4b_save 필수).
    # tooltip-grid는 Grid 시험 프로필에서 Grid가 맡는 화면 위에 툴팁이 뜨지 않고 선물 메뉴에서는 뜨는지 본다(ST12, p4b_save 필수, 저장 없음).
    # gear-dualwield는 쌍수 단검에 패널이 보낸 UID와 UID 0의 손 지정·거절을 시험하고 입력 세이브로 원복한다(-Save 필수, 저장 없음).
    # gear-foreign-uid는 NPC에게서 옮긴 단검과 다른 주인의 UID를 붙인 장비에서 미리 보기·착용 대상 적용·오브 1개 차감을 검증한다.
    # 보호 UID를 단 착용 투구는 미리 보기·사용 모두 거절하고 오브와 두 투구를 보존하는지도 확인한다(-Save p4b_save, 저장 없음).
    # 가방 줄에서 쓴 화폐가 가방 투구에만 붙고, 가방에 대상이 없으면 착용 투구로 가지 않고 거절되는지도 본다.
    [ValidateSet("", "h27", "es", "react", "save", "cleanup", "gems", "firstinstall", "choices", "newgame", "dev10", "showcase", "preserve", "gen1gate", "spells", "items", "melee", "bow", "map", "passive", "passive2", "passive3", "passive4", "gems2", "grid", "tooltipprobe", "tooltip", "namesprobe-write", "namesprobe-verify", "names", "names-trade", "names-showcase-write", "tooltip-grid", "names-uninstall-write", "names-uninstall-verify", "names-legacy-write", "names-legacy-verify", "gear-dualwield", "gear-foreign-uid")]
    [string]$Only = "",
    [string]$OutSave = "",
    [string[]]$PreserveSaves = @(),
    # showcase에서 한 묶음만 돌린다. cyclone은 회오리바람, gear는 고정 옵션 장비와 그 장비가 쓰는 젬, tree는 패시브 트리의 작동 표시, gems는 젬을 가득 채운 스킬 화면과 보조에 따라 달라지는 전투, coc는 갖춘 빌드의 치명타 시 시전 발동 횟수 측정이다.
    [ValidateSet("", "cyclone", "gear", "tree", "gems", "coc", "popular", "conditions", "impacts", "eviscerate", "skill", "combo")]
    [string]$Scenes = "",
    # -Scenes skill이 보여 줄 젬 하나. 예: gem.Fireball
    [string]$Gem = ""
)

$ErrorActionPreference = "Stop"

function Normalize-SaveStem([string]$Name, [string]$ParamName) {
    $trimmed = $Name.Trim()
    if ([string]::IsNullOrWhiteSpace($trimmed)) {
        return ""
    }
    if ($trimmed -match '[\x00-\x1F\r\n<>:"/\\|?*]' -or $trimmed.Contains("..")) {
        throw "Parameter -$ParamName must be a valid Windows save filename/stem without path separators, colons, or forbidden characters."
    }
    if ($trimmed.EndsWith(".ess", [System.StringComparison]::OrdinalIgnoreCase)) {
        $trimmed = $trimmed.Substring(0, $trimmed.Length - 4)
    }
    return $trimmed
}

function Assert-AutoTestSaveSlots([string]$Baseline, [string]$Temporary, [string]$Mode, [string]$Out = "") {
    $comparison = [System.StringComparison]::OrdinalIgnoreCase
    $checkpointPattern = '^' + [regex]::Escape($Temporary) + '_h_restore(?:_[0-9]+_[0-9]+)?$'
    $usesFinalSlot = $Mode -in "cleanup", "gems", "firstinstall", "choices", "spells", "items", "melee", "bow", "map", "passive", "passive2", "passive3", "passive4", "gems2", "grid"
    $effectiveOut = if (-not [string]::IsNullOrWhiteSpace($Out)) { $Out } elseif ($usesFinalSlot) { $Temporary + '_final' } else { "" }
    $usesTempSlot = $Mode -notin "namesprobe-write", "namesprobe-verify", "names" -and $Mode -notlike 'names-*'
    if (($usesTempSlot -and ($Temporary.Equals($Baseline, $comparison) -or $Baseline -match $checkpointPattern)) -or
        (-not [string]::IsNullOrWhiteSpace($effectiveOut) -and $effectiveOut.Equals($Baseline, $comparison))) {
        throw "Refusing to arm AutoTest: -TempSave, -OutSave and derived save names must differ from -Save."
    }
}

function Get-AutoTestPaths {
    $skseDir = Join-Path ([Environment]::GetFolderPath("MyDocuments")) "My Games\Skyrim Special Edition\SKSE"
    return @{
        SkseDir = $skseDir
        MarkerPath = Join-Path $skseDir "SkyrimPoE.autotest"
        ReportPath = Join-Path $skseDir "SkyrimPoE.autotest.log"
    }
}

switch ($Action) {
    "arm" {
        if ($Only -in "passive", "passive2", "passive3", "passive4", "gems2", "grid" -and -not $Save) { $Save = "p4b_save" }
        $cleanSave = Normalize-SaveStem $Save "Save"
        if ($Only -eq "gems2" -and $cleanSave -ine "p4b_save") {
            throw "Refusing to arm AutoTest: -Only gems2 requires -Save p4b_save."
        }
        $cleanTemp = Normalize-SaveStem $TempSave "TempSave"
        if ([string]::IsNullOrWhiteSpace($cleanTemp)) {
            throw "Parameter -TempSave cannot be empty."
        }
        $cleanOut = Normalize-SaveStem $OutSave "OutSave"
        if ($Only -eq "choices" -and (($cleanSave -ine 'p4b_first_in' -and $cleanSave -cnotmatch '^p3_input_[0-9]+$') -or $cleanOut -cnotmatch '^p3_choice_[0-9]+$' -or -not $Quit)) {
            throw 'AutoTest choices requires -Save p4b_first_in or p3_input_<digits>, -OutSave p3_choice_<digits> and -Quit:$true.'
        }
        if ($Only -eq "tooltip" -and (-not $cleanSave -or $cleanOut)) {
            throw "AutoTest tooltip requires -Save and does not accept -OutSave."
        }
        if ($Only -eq "tooltipprobe" -and -not $cleanOut) {
            throw "Refusing to arm AutoTest: -Only tooltipprobe requires -OutSave <save_stem>."
        }
        if ($Only -eq "namesprobe-write" -and (-not $cleanSave -or -not $cleanOut)) {
            throw "AutoTest namesprobe-write requires -Save and -OutSave."
        }
        if ($Only -eq "namesprobe-verify" -and (-not $cleanSave -or $PSBoundParameters.ContainsKey("OutSave"))) {
            throw "AutoTest namesprobe-verify requires -Save and does not accept -OutSave."
        }
        if ($Only -eq "names" -and (-not $cleanSave -or $PSBoundParameters.ContainsKey("OutSave"))) {
            throw "AutoTest names requires -Save and does not accept -OutSave."
        }
        if ($Only -eq "tooltip-grid" -and ($cleanSave -ine 'p4b_save' -or $PSBoundParameters.ContainsKey("OutSave") -or -not $Quit)) {
            throw "AutoTest tooltip-grid requires -Save p4b_save and -Quit:`$true, and does not accept -OutSave."
        }
        if ($Only -in "gear-dualwield", "gear-foreign-uid" -and (-not $cleanSave -or $PSBoundParameters.ContainsKey("OutSave") -or -not $Quit)) {
            throw "AutoTest $Only requires -Save and -Quit:`$true, and does not accept -OutSave."
        }
        if ($Only -like 'names-*') {
            $writes = $Only -like '*-write'
            if (-not $Quit -or -not $cleanSave) {
                throw "AutoTest $Only requires -Save and -Quit:`$true."
            }
            if (($writes -or $Only -eq 'names-trade') -ne ($cleanSave -ieq 'p4b_save')) {
                throw "AutoTest $Only requires p4b_save for preparation and a fixture slot for verification."
            }
            if ($Only -eq 'names-uninstall-verify' -and $cleanSave -notlike '*_nospoe') {
                throw "AutoTest names-uninstall-verify requires a -Save ending in _nospoe."
            }
            if (($writes -and -not $cleanOut) -or (-not $writes -and $PSBoundParameters.ContainsKey('OutSave'))) {
                throw "AutoTest $Only requires -OutSave for write modes only."
            }
        }
        $cleanPreserve = @()
        foreach ($rawItem in $PreserveSaves) {
            if ($null -eq $rawItem) { continue }
            foreach ($piece in ($rawItem -split ',')) {
                $stem = Normalize-SaveStem $piece "PreserveSaves"
                if ([string]::IsNullOrWhiteSpace($stem)) {
                    throw "Parameter -PreserveSaves cannot contain empty entries."
                }
                $cleanPreserve += $stem
            }
        }
        if ($Only -in "cleanup", "gems", "firstinstall", "choices", "save", "es", "react", "newgame", "showcase", "preserve", "gen1gate", "spells", "items", "melee", "bow", "map", "passive", "passive2", "passive3", "passive4", "gems2", "grid", "tooltipprobe", "tooltip", "namesprobe-write", "namesprobe-verify", "names" -and -not $Quit) {
            throw "Refusing to arm AutoTest: -Only $Only requires -Quit:`$true."
        }
        if ($Only -eq "dev10") {
            if ($PSBoundParameters.ContainsKey("Save") -or $PSBoundParameters.ContainsKey("PreserveSaves")) {
                throw 'AutoTest dev10 starts a new game and does not accept -Save or -PreserveSaves.'
            }
            if ($cleanOut -cnotmatch '\Adev10_[0-9]{1,12}\z' -or -not $Quit) {
                throw 'AutoTest dev10 requires -OutSave dev10_<1 to 12 digits> and -Quit:$true.'
            }
        } elseif ($Only -in "newgame", "showcase") {
            if (-not [string]::IsNullOrWhiteSpace($cleanSave)) {
                throw "Refusing to arm AutoTest: -Only $Only does not accept -Save."
            }
            if ([string]::IsNullOrWhiteSpace($cleanOut)) {
                throw "Refusing to arm AutoTest: -Only $Only requires -OutSave <save_stem>."
            }
            if ($cleanPreserve.Count -gt 0) {
                throw "Refusing to arm AutoTest: -PreserveSaves is only valid with -Only preserve."
            }
        } elseif ($Only -eq "preserve") {
            if (-not [string]::IsNullOrWhiteSpace($cleanSave)) {
                throw "Refusing to arm AutoTest: -Only preserve does not accept -Save."
            }
            if (-not [string]::IsNullOrWhiteSpace($cleanOut)) {
                throw "Refusing to arm AutoTest: -Only preserve uses fixed <stem>_out outputs and does not accept -OutSave."
            }
            if ($cleanPreserve.Count -lt 1 -or $cleanPreserve.Count -gt 16) {
                throw "Refusing to arm AutoTest: -Only preserve requires 1 to 16 entries in -PreserveSaves."
            }
            $comparison = [System.StringComparison]::OrdinalIgnoreCase
            for ($i = 0; $i -lt $cleanPreserve.Count; $i++) {
                $a = $cleanPreserve[$i]
                $aOut = $a + "_out"
                for ($j = 0; $j -lt $cleanPreserve.Count; $j++) {
                    $b = $cleanPreserve[$j]
                    if ($i -lt $j -and $a.Equals($b, $comparison)) {
                        throw "Refusing to arm AutoTest: duplicate stem '$a' in -PreserveSaves."
                    }
                    if ($b.Equals($aOut, $comparison)) {
                        throw "Refusing to arm AutoTest: preserve output '$aOut' collides with input '$b'."
                    }
                }
            }
        } else {
            if ($cleanPreserve.Count -gt 0) {
                throw "Refusing to arm AutoTest: -PreserveSaves is only valid with -Only preserve."
            }
            if ([string]::IsNullOrWhiteSpace($cleanSave)) {
                throw "Action 'arm' requires -Save <save_stem>."
            }
            Assert-AutoTestSaveSlots $cleanSave $cleanTemp $Only $cleanOut
        }
        $paths = Get-AutoTestPaths
        $skseDir = $paths.SkseDir
        $markerPath = $paths.MarkerPath
        $lines = @(
            "# SkyrimPoE Stage 2 AutoTest marker (consumed on startup)"
        )
        if ($cleanSave) {
            $lines += "save=$cleanSave"
        }
        $lines += @(
            "temp_save=$cleanTemp"
            ("quit=" + ($Quit.ToString().ToLowerInvariant()))
            "consume_marker=true"
        )
        if ($cleanOut) {
            $lines += "out_save=$cleanOut"
        }
        if ($cleanPreserve.Count -gt 0) {
            $lines += ("preserve_saves=" + ($cleanPreserve -join ","))
        }
        if ($Only) {
            $lines += "only=$Only"
        }
        if ($Scenes) {
            if ($Only -ne "showcase") { throw "Refusing to arm AutoTest: -Scenes requires -Only showcase." }
            $lines += "scenes=$Scenes"
        }
        if (($Scenes -eq "skill") -ne [bool]$Gem) { throw "Refusing to arm AutoTest: -Scenes skill and -Gem go together." }
        if ($Gem) {
            if ($Gem -notmatch '^gem\.[A-Za-z0-9]+$') { throw "Refusing to arm AutoTest: bad gem id $Gem." }
            $lines += "gem=$Gem"
        }
        $timeoutDisplay = "DLL default"
        if ($PSBoundParameters.ContainsKey("TimeoutSec")) {
            $lines += "timeout_sec=$TimeoutSec"
            $timeoutDisplay = "$($TimeoutSec)s"
        } elseif ($Only -eq "dev10") {
            $lines += "timeout_sec=1800"
            $timeoutDisplay = "1800s"
        } elseif ($Only -eq "showcase") {
            $lines += "timeout_sec=1200"
            $timeoutDisplay = "1200s"
        }
        if ($WhatIfPreference) {
            $lines | Write-Output
        }
        if ($PSCmdlet.ShouldProcess($markerPath, "Write AutoTest marker")) {
            if (-not (Test-Path $skseDir)) {
                New-Item -ItemType Directory -Path $skseDir -Force | Out-Null
            }
            $utf8 = [System.Text.UTF8Encoding]::new($false)
            if ($Only -in "dev10", "showcase") {
                # SKSE 로그 폴더는 공유한다. 다른 시험이 준비한 표지는 덮어쓰지 않는다.
                $bytes = $utf8.GetBytes(($lines -join [Environment]::NewLine) + [Environment]::NewLine)
                $file = [System.IO.File]::Open($markerPath, [System.IO.FileMode]::CreateNew,
                    [System.IO.FileAccess]::Write, [System.IO.FileShare]::None)
                try { $file.Write($bytes, 0, $bytes.Length) } finally { $file.Dispose() }
            } else {
                [System.IO.File]::WriteAllLines($markerPath, $lines, $utf8)
            }
            Write-Host "Armed AutoTest marker: $markerPath"
            $onlyDisplay = if ($Only) { $Only } else { "all" }
            $outDisplay = if ($cleanOut) { ", out_save=$cleanOut" } else { "" }
            Write-Host "Target save: $cleanSave (temp_save=$cleanTemp$outDisplay, quit=$Quit, timeout=$timeoutDisplay, only=$onlyDisplay)"
            Write-Host "Note: Skyrim is NOT launched by this script. Launch SKSE via MO2 when ready."
            if ($Only -eq "tooltip-grid") {
                Write-Host "tooltip-grid needs the Grid test profile. Launch it with tools/launch-mo2-profile.ps1 -Mo2Root <MO2 folder> -ProfileName <Grid test profile>, which restores MO2's selected profile afterwards."
            }
        }
    }
    "disarm" {
        $paths = Get-AutoTestPaths
        $markerPath = $paths.MarkerPath
        if (Test-Path $markerPath) {
            if ($PSCmdlet.ShouldProcess($markerPath, "Remove AutoTest marker")) {
                Remove-Item -Path $markerPath -Force -Confirm:$false
                Write-Host "Removed AutoTest marker: $markerPath"
            }
        } else {
            Write-Host "AutoTest marker is not present."
        }
    }
    "status" {
        $paths = Get-AutoTestPaths
        $markerPath = $paths.MarkerPath
        $reportPath = $paths.ReportPath
        $armed = Test-Path $markerPath
        $hasReport = Test-Path $reportPath
        Write-Host "Armed: $armed"
        if ($armed) {
            Get-Content -Path $markerPath -Encoding UTF8 | ForEach-Object { Write-Host "  $_" }
        }
        Write-Host "Report exists: $hasReport"
        if ($hasReport) {
            $fi = Get-Item $reportPath
            Write-Host ("Report updated: " + $fi.LastWriteTime.ToString("yyyy-MM-dd HH:mm:ss"))
        }
    }
    "report" {
        $paths = Get-AutoTestPaths
        $reportPath = $paths.ReportPath
        if (-not (Test-Path $reportPath)) {
            Write-Host "No AutoTest report found at $reportPath"
            exit 1
        }
        Get-Content -Path $reportPath -Encoding UTF8
    }
}
