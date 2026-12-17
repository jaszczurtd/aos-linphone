#!/usr/bin/env bash
# cpd.sh [--output-dir <dir>] [--pmd <executable>] [--minimum-tokens <n>]
#
# Copy/paste detection over the aos-linphone sources with PMD CPD: a pinned
# PMD, C and C++ sources (.c .cc .cpp .cxx, CPD language cpp) at 100 tokens,
# Python at 50, production code and tests in separate scans, XML reports and
# the share of duplicated tokens per area.
#
# Scope: the files of the repository (in a git checkout the tracked and the
# new ones, without ignored files; elsewhere all but build output) outside
# third_party, so not the linphone-sdk submodule. Headers are not scanned.
# A file below a directory named tests or Tests belongs to the test scan.
# The Python scan runs only when the repository has Python files.
#
#   --output-dir      reports and source lists (default .build/cpd)
#   --pmd             a PMD executable instead of the pinned one
#   --minimum-tokens  the C threshold (default 100); Python stays at 50
#
# The first run downloads PMD into .build/tools/pmd and checks its SHA-256.
# It needs a Java runtime (Debian/Ubuntu: default-jre-headless), curl or
# wget, and unzip. Exit status: 0 no duplicate group, 1 duplicate groups
# (listed), 2 the tool or its report failed.
set -euo pipefail
export LC_ALL=C.UTF-8
# a failing command is an error of the tool (2), not a duplicate (1)
set -E
trap 'exit 2' ERR

PMD_VERSION=7.26.0
PMD_URL=https://github.com/pmd/pmd/releases/download/pmd_releases%2F7.26.0/pmd-dist-7.26.0-bin.zip
PMD_SHA256=9f55cb7ff0e9f9a66dd2f005eaa370e84c8a4cd971b134aa14a930c4a283ebc9
MINIMUM_TOKENS=100
PYTHON_MINIMUM_TOKENS=50

repo=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
out=$repo/.build/cpd
pmd=
tokens=$MINIMUM_TOKENS

die() {
    echo "cpd: $*" >&2
    exit 2
}

while [[ $# -gt 0 ]]; do
    case $1 in
    --output-dir | --pmd | --minimum-tokens)
        [[ $# -ge 2 ]] || die "$1 needs a value"
        case $1 in
        --output-dir) out=$2 ;;
        --pmd) pmd=$2 ;;
        --minimum-tokens) tokens=$2 ;;
        esac
        shift 2
        ;;
    -h | --help)
        sed -n '2,/^set -euo/{/^set -euo/d;s/^# \{0,1\}//;p}' "$0"
        exit 0
        ;;
    *) die "unknown argument $1" ;;
    esac
done
[[ $tokens =~ ^[1-9][0-9]*$ ]] || die "the minimum token count must be a positive number"
out=$(realpath -m "$out")

work=
trap '[[ -z $work ]] || rm -rf -- "$work"' EXIT

# ensure_pmd: the pinned PMD in .build/tools/pmd, downloaded once
ensure_pmd() {
    local tools=$repo/.build/tools/pmd stamp="$PMD_VERSION $PMD_SHA256"
    local home=$tools/pmd-bin-$PMD_VERSION
    pmd=$home/bin/pmd
    [[ -x $pmd && $(cat "$tools/installed" 2> /dev/null) == "$stamp" ]] && return
    command -v unzip > /dev/null || die "unzip is missing (Debian/Ubuntu: sudo apt install unzip)"
    mkdir -p "$tools"
    work=$(mktemp -d "$tools/download.XXXXXX")
    echo "cpd: downloading PMD $PMD_VERSION"
    if command -v curl > /dev/null; then
        curl -fLsS --retry 2 -o "$work/pmd.zip" "$PMD_URL" || die "could not download $PMD_URL"
    elif command -v wget > /dev/null; then
        wget -q -O "$work/pmd.zip" "$PMD_URL" || die "could not download $PMD_URL"
    else
        die "curl or wget is needed to download PMD"
    fi
    printf '%s  %s\n' "$PMD_SHA256" "$work/pmd.zip" | sha256sum -c --status - ||
        die "the PMD archive does not have SHA-256 $PMD_SHA256"
    unzip -q "$work/pmd.zip" -d "$work/files" || die "could not unpack the PMD archive"
    [[ -x $work/files/pmd-bin-$PMD_VERSION/bin/pmd ]] ||
        die "no pmd-bin-$PMD_VERSION/bin/pmd in the PMD archive"
    rm -rf -- "$home" "$tools/installed"
    mv -- "$work/files/pmd-bin-$PMD_VERSION" "$home"
    echo "$stamp" > "$tools/installed"
    rm -rf -- "$work"
    work=
}

command -v java > /dev/null || die "Java is missing (Debian/Ubuntu: sudo apt install default-jre-headless)"
if [[ -n $pmd ]]; then
    [[ -f $pmd && -x $pmd ]] || die "no PMD executable $pmd"
    pmd=$(realpath -e "$pmd")
else
    ensure_pmd
fi
pmd_version=$("$pmd" --version 2>&1 | grep -m 1 -o 'PMD [0-9][^ ]*' || true)
[[ -n $pmd_version ]] || die "$pmd does not run (pmd --version)"
note=
[[ $pmd_version == "PMD $PMD_VERSION" ]] || note=", not the pinned $PMD_VERSION"
echo "cpd: $pmd_version ($pmd$note)"

# The source lists: production C, test C and Python, absolute paths
mkdir -p "$out"
production=$out/production_sources.txt
tests=$out/tests_sources.txt
python=$out/python_sources.txt
: > "$production"
: > "$tests"
: > "$python"
list_files() {
    if git -C "$repo" rev-parse --is-inside-work-tree > /dev/null 2>&1; then
        git -C "$repo" ls-files -z --cached --others --exclude-standard
    else
        (cd "$repo" && find . \( -name .git -o -name .build -o -path './build*' \
            -o -name __pycache__ \) -prune -o -type f -print0) | sed -z 's|^\./||'
    fi
}
skipped=0
while IFS= read -r -d '' file; do
    case /$file in
    */third_party/*) continue ;;
    *$'\n'*) skipped=$((skipped + 1)); continue ;;
    esac
    [[ -f $repo/$file && ! -L $repo/$file ]] || continue
    case ${file,,} in
    *.c | *.cc | *.cpp | *.cxx)
        case /$file in
        */tests/* | */Tests/*) echo "$repo/$file" >> "$tests" ;;
        *) echo "$repo/$file" >> "$production" ;;
        esac
        ;;
    *.py) echo "$repo/$file" >> "$python" ;;
    esac
done < <(list_files)
[[ $skipped == 0 ]] || echo "cpd: $skipped file(s) with a line break in the name left out"
for list in "$production" "$tests" "$python"; do
    LC_ALL=C sort -o "$list" "$list"
done
echo "cpd: $(wc -l < "$production") production and $(wc -l < "$tests") test C files," \
    "$(wc -l < "$python") Python files"

# scan <label> <language> <minimum tokens> <source list>: the XML report
scan() {
    local label=$1 language=$2 minimum=$3 list=$4
    local report=$out/${label}_cpd.xml log=$out/${label}_pmd.log
    [[ -s $list ]] || die "the $label source list is empty"
    rm -f -- "$report"
    if ! PMD_JAVA_OPTS=${PMD_JAVA_OPTS:--Xmx512m} "$pmd" cpd --minimum-tokens "$minimum" \
        --language "$language" --file-list "$list" --format xml --report-file "$report" \
        --relativize-paths-with "$repo" --no-fail-on-violation > "$log" 2>&1; then
        cat -- "$log" >&2
        die "PMD CPD failed for $label (log $log)"
    fi
    [[ -f $report ]] || die "PMD CPD wrote no report $report"
}

# summarize <report>: lines "G <tokens> <locations>" for the duplicate
# groups, "C <area> <duplicated tokens> <tokens>" for the share of
# duplicated tokens; stops with status 2 on a report it cannot read. The
# records are the XML tags, so the layout of the lines does not matter; the
# code fragments are skipped.
summarize() {
    root=$repo/ awk -v RS='<' '
    function attr(name,   value) {
        if (!match($0, "[ \t\n]" name "=\"[^\"]*\""))
            return ""
        value = substr($0, RSTART + length(name) + 3, RLENGTH - length(name) - 4)
        gsub(/&quot;/, "\"", value); gsub(/&apos;/, "\047", value)
        gsub(/&lt;/, "<", value); gsub(/&gt;/, ">", value); gsub(/&amp;/, "\\&", value)
        return value
    }
    function bad(what) {
        printf "cpd: %s in %s\n", what, FILENAME > "/dev/stderr"
        failed = 1
        exit 2
    }
    function area(path) {
        if (path ~ /\.[Pp][Yy]$/) return "python"
        if (("/" path) ~ /\/[Tt]ests\//) return "tests"
        if (path ~ /^apps\//) return "apps"
        if (path ~ /^compat\//) return "compat"
        if (path ~ /^devices\//) return "devices"
        if (path ~ /^drivers\//) return "drivers"
        if (path ~ /^tools\//) return "tools"
        return "other"
    }
    fragment { if ($0 ~ /^\/codefragment>/) fragment = 0; next }
    /^\/pmd-cpd>/ { closed = 1; next }
    /^codefragment>/ { fragment = 1; next }
    /^duplication[ \t\n>]/ {
        group_tokens = attr("tokens")
        if (group_tokens !~ /^[0-9]+$/) bad("a duplication without tokens")
        in_group = 1; locations = ""; count = 0
        next
    }
    /^\/duplication>/ {
        if (count < 2) bad("a duplication with fewer than two files")
        groups++
        printf "G\t%d\t%s\n", group_tokens, locations
        in_group = 0
        next
    }
    /^file[ \t\n]/ {
        path = attr("path")
        if (path == "") bad("a file without a path")
        # PMD 7.26 keeps the absolute paths of the source lists
        if (index(path, ENVIRON["root"]) == 1) path = substr(path, length(ENVIRON["root"]) + 1)
        if (!in_group) {
            total = attr("totalNumberOfTokens")
            if (total !~ /^[0-9]+$/ || (path in tokens)) bad("an invalid file summary for " path)
            tokens[path] = total
            files++
            next
        }
        line = attr("line"); begin = attr("begintoken"); end = attr("endtoken")
        if (line !~ /^[0-9]+$/ || line < 1 || begin !~ /^[0-9]+$/ || end !~ /^[0-9]+$/ || end + 0 < begin + 0)
            bad("an invalid duplication entry for " path)
        used[path] = 1
        n = ++ranges[path]
        first[path, n] = begin + 0; last[path, n] = end + 0
        locations = locations (count++ ? " <-> " : "") path ":" line
        next
    }
    END {
        if (failed) exit 2
        if (!closed || in_group || fragment) bad("an incomplete report")
        if (!files) bad("no file summaries")
        for (path in used)
            if (!(path in tokens)) bad("a duplication in " path ", which has no file summary")
        for (path in tokens) {
            a = area(path)
            all[a] += tokens[path]
            n = ranges[path]
            if (!n) continue
            # the union of the token ranges of the file
            for (i = 1; i <= n; i++) { b[i] = first[path, i]; e[i] = last[path, i] }
            for (i = 2; i <= n; i++)
                for (j = i; j > 1 && b[j - 1] > b[j]; j--) {
                    t = b[j]; b[j] = b[j - 1]; b[j - 1] = t
                    t = e[j]; e[j] = e[j - 1]; e[j - 1] = t
                }
            lo = b[1]; hi = e[1]
            for (i = 2; i <= n; i++) {
                if (b[i] <= hi + 1) { if (e[i] > hi) hi = e[i]; continue }
                dup[a] += hi - lo + 1; lo = b[i]; hi = e[i]
            }
            dup[a] += hi - lo + 1
        }
        n = split("apps compat devices drivers tools other tests python", order, " ")
        for (i = 1; i <= n; i++)
            if (all[order[i]]) {
                printf "C\t%s\t%d\t%d\n", order[i], dup[order[i]], all[order[i]]
                sum += all[order[i]]; sum_dup += dup[order[i]]
            }
        printf "C\tglobal\t%d\t%d\n", sum_dup, sum
    }' "$1"
}

# report <name> <minimum tokens> <report>: the groups, most tokens first,
# and the share of duplicated tokens; the count of groups goes to $found
report() {
    local name=$1 minimum=$2 summary kind count
    summary=$(summarize "$3") || exit 2
    count=$(grep -c '^G' <<< "$summary" || true)
    echo "CPD $name: $count duplicate group(s) at >= $minimum tokens."
    grep '^G' <<< "$summary" | LC_ALL=C sort -t $'\t' -k2,2nr -k3,3 |
        awk -F '\t' '{ printf "  %4d tokens: %s\n", $2, $3 }' || true
    echo "CPD $name duplicated tokens:"
    grep '^C' <<< "$summary" | while IFS=$'\t' read -r kind area duplicated total; do
        awk -v a="$area" -v d="$duplicated" -v t="$total" \
            'BEGIN { printf "  %-8s %7.3f%% (%d/%d tokens)\n", a, t ? 100 * d / t : 0, d, t }'
    done
    found=$((found + count))
}

scan production cpp "$tokens" "$production"
scan tests cpp "$tokens" "$tests"
rm -f -- "$out/python_cpd.xml" "$out/python_pmd.log"
[[ ! -s $python ]] || scan python python "$PYTHON_MINIMUM_TOKENS" "$python"
found=0
report production "$tokens" "$out/production_cpd.xml"
report tests "$tokens" "$out/tests_cpd.xml"
[[ ! -s $python ]] || report python "$PYTHON_MINIMUM_TOKENS" "$out/python_cpd.xml"
if [[ $found -gt 0 ]]; then
    echo "cpd: $found duplicate group(s); XML reports in $out" >&2
    exit 1
fi
echo "cpd: no duplicate group at the C and Python thresholds; XML reports in $out"
