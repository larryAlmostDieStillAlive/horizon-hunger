# Converts the Markdown docs into plain text for the release zip.
# Handles what the docs use: headings, tables, links, images, bold, inline
# code and fenced blocks (copied verbatim, e.g. license text).

function ConvertTo-PlainText([string]$markdown) {
    $lines = $markdown -split "\r?\n"
    $out = New-Object System.Collections.Generic.List[string]
    $table = New-Object System.Collections.Generic.List[object]
    $inFence = $false

    function Format-Inline([string]$s) {
        $s = [regex]::Replace($s, '!\[([^\]]*)\]\(([^)]+)\)', '$1: $2')           # image
        $s = [regex]::Replace($s, '\[([^\]]+)\]\((https?://[^)]+)\)', '$1 ($2)')  # web link
        $s = [regex]::Replace($s, '\[([^\]]+)\]\(([^)]+)\)', '$1')                # local link
        $s = [regex]::Replace($s, '\*\*([^*]+)\*\*', '$1')                         # bold
        $s = [regex]::Replace($s, '`([^`]+)`', '$1')                               # inline code
        return $s
    }

    function Flush-Table {
        if ($table.Count -eq 0) { return }
        $rows = @($table | Where-Object { -not ($_ -join '' -match '^[\s:\-]*$') })
        $cols = ($rows | ForEach-Object { $_.Count } | Measure-Object -Maximum).Maximum
        $width = @(0) * $cols
        foreach ($r in $rows) { for ($i = 0; $i -lt $r.Count; $i++) { $width[$i] = [Math]::Max($width[$i], $r[$i].Length) } }
        for ($n = 0; $n -lt $rows.Count; $n++) {
            $r = $rows[$n]
            $cells = for ($i = 0; $i -lt $r.Count; $i++) { $r[$i].PadRight($width[$i]) }
            $out.Add(('  ' + ($cells -join '   ')).TrimEnd())
            if ($n -eq 0) { $out.Add('  ' + (($width | ForEach-Object { '-' * $_ }) -join '   ')) }
        }
        $table.Clear()
    }

    foreach ($line in $lines) {
        if ($line -match '^\s*```') { Flush-Table; $inFence = -not $inFence; continue }
        if ($inFence) { $out.Add($line); continue }
        if ($line -match '^\s*\|') {
            $cells = $line.Trim().Trim('|').Split('|') | ForEach-Object { Format-Inline $_.Trim() }
            $table.Add(@($cells))
            continue
        }
        Flush-Table
        if ($line -match '^(#{1,6})\s+(.*)$') {
            $title = Format-Inline $matches[2]
            if ($out.Count -and $out[$out.Count - 1] -ne '') { $out.Add('') }
            switch ($matches[1].Length) {
                1 { $out.Add($title.ToUpper()); $out.Add('=' * $title.Length) }
                2 { $out.Add($title); $out.Add('-' * $title.Length) }
                default { $out.Add($title) }
            }
            continue
        }
        $out.Add((Format-Inline $line))
    }
    Flush-Table
    return ($out -join "`r`n")
}
