#!/bin/sh
# Downloads the mozc data that the dictionary is compiled from into data/mozc/.
# To update the data, change the commit below and rerun this script.
set -eu

commit=849994351a2f420191d147ae61ddd97b573c6c0b

cd "$(dirname "$0")/../data/mozc"
curl --fail --location --compressed --parallel --remote-name-all \
	"https://raw.githubusercontent.com/google/mozc/$commit/{LICENSE,src/data/rules/segmenter.def}" \
	"https://raw.githubusercontent.com/google/mozc/$commit/src/data/dictionary_oss/{id.def,connection_single_column.txt,collocation.txt}" \
	"https://raw.githubusercontent.com/google/mozc/$commit/src/data/dictionary_oss/dictionary0[0-9].txt" \
	"https://raw.githubusercontent.com/google/mozc/$commit/src/data/{symbol/symbol,emoji/emoji_data,emoticon/emoticon,single_kanji/single_kanji}.tsv"
