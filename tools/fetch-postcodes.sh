#!/bin/sh
# Generates data/postcode.tsv, whose lines are "<postcode>\t<address>", from the
# data of Japan Post with mozc's script. Japan Post does not claim copyright on it.
# To update the data, change the commit of the snapshots below and rerun this script.
set -eu

snapshot=fcb89b058f3dc8d1b97de2216bf44c7a78406350
mozc=849994351a2f420191d147ae61ddd97b573c6c0b

cd "$(dirname "$0")/../data"
tmp=$(mktemp -d)
trap 'rm -r "$tmp"' EXIT
mkdir "$tmp/csv"

curl --fail --location --create-dirs --output "$tmp/mozc/dictionary/#1.py" \
	"https://raw.githubusercontent.com/google/mozc/$mozc/src/dictionary/{gen_zip_code_seed,zip_code_util}.py"
curl --fail --location --output "$tmp/#1.zip" \
	"https://raw.githubusercontent.com/hiroyuki-komatsu/japanpost_zipcode/$snapshot/{ken_all,jigyosyo}.zip"
unzip -p "$tmp/ken_all.zip" KEN_ALL.CSV > "$tmp/csv/ken_all.csv"
unzip -p "$tmp/jigyosyo.zip" JIGYOSYO.CSV > "$tmp/csv/jigyosyo.csv"

python3 -I -c 'import runpy, sys
sys.path.insert(0, sys.argv.pop(1))
runpy.run_module("dictionary.gen_zip_code_seed", run_name="__main__", alter_sys=True)' \
	"$tmp/mozc" --zip_code="$tmp/csv/ken_all.csv" --jigyosyo="$tmp/csv/jigyosyo.csv" \
	--output="$tmp/seed.tsv"
cut -f 1,5 "$tmp/seed.tsv" > postcode.tsv
