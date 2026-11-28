#!/usr/bin/env python3
"""iOS の VoiceOver が点字ディスプレイへ送ってくる 41 バイトの出力レポートを、日本語の点字（かな・数字・英字）として読む。

前提設定: iPhone の 設定 > アクセシビリティ > VoiceOver > 点字 の出力表が日本語になっていること。
読めないマスは Unicode 点字文字（U+2800 + 値、例: ⣿）のまま残す。
"""


def dots(*numbers):
    """点 1〜8 の番号リストを 1 バイト（ビット 0〜7）に変換する。"""
    value = 0
    for n in numbers:
        value |= 1 << (n - 1)
    return value


KANA = {
    dots(1): "ア", dots(1, 2): "イ", dots(1, 4): "ウ", dots(1, 2, 4): "エ", dots(2, 4): "オ",
    dots(1, 6): "カ", dots(1, 2, 6): "キ", dots(1, 4, 6): "ク", dots(1, 2, 4, 6): "ケ", dots(2, 4, 6): "コ",
    dots(1, 5, 6): "サ", dots(1, 2, 5, 6): "シ", dots(1, 4, 5, 6): "ス", dots(1, 2, 4, 5, 6): "セ", dots(2, 4, 5, 6): "ソ",
    dots(1, 3, 5): "タ", dots(1, 2, 3, 5): "チ", dots(1, 3, 4, 5): "ツ", dots(1, 2, 3, 4, 5): "テ", dots(2, 3, 4, 5): "ト",
    dots(1, 3): "ナ", dots(1, 2, 3): "ニ", dots(1, 3, 4): "ヌ", dots(1, 2, 3, 4): "ネ", dots(2, 3, 4): "ノ",
    dots(1, 3, 6): "ハ", dots(1, 2, 3, 6): "ヒ", dots(1, 3, 4, 6): "フ", dots(1, 2, 3, 4, 6): "ヘ", dots(2, 3, 4, 6): "ホ",
    dots(1, 3, 5, 6): "マ", dots(1, 2, 3, 5, 6): "ミ", dots(1, 3, 4, 5, 6): "ム", dots(1, 2, 3, 4, 5, 6): "メ", dots(2, 3, 4, 5, 6): "モ",
    dots(3, 4): "ヤ", dots(3, 4, 6): "ユ", dots(3, 4, 5): "ヨ",
    dots(1, 5): "ラ", dots(1, 2, 5): "リ", dots(1, 4, 5): "ル", dots(1, 2, 4, 5): "レ", dots(2, 4, 5): "ロ",
    dots(3): "ワ", dots(3, 5): "ヲ", dots(3, 5, 6): "ン", dots(2): "ッ", dots(2, 5): "ー",
    dots(2, 5, 6): "。", dots(2, 6): "？", dots(2, 3, 5): "！",
}

VOICED = dict(zip("カキクケコサシスセソタチツテトハヒフヘホウ", "ガギグゲゴザジズゼゾダヂヅデドバビブベボヴ"))
SEMI_VOICED = dict(zip("ハヒフヘホ", "パピプペポ"))
YOON_ROW = {
    "カ": "キャ", "ク": "キュ", "コ": "キョ", "サ": "シャ", "ス": "シュ", "ソ": "ショ",
    "タ": "チャ", "ツ": "チュ", "ト": "チョ", "ナ": "ニャ", "ヌ": "ニュ", "ノ": "ニョ",
    "ハ": "ヒャ", "フ": "ヒュ", "ホ": "ヒョ", "マ": "ミャ", "ム": "ミュ", "モ": "ミョ",
    "ラ": "リャ", "ル": "リュ", "ロ": "リョ",
    "チ": "ティ", "シ": "スィ", "エ": "イェ",
}
DIGITS = {
    dots(1): "1", dots(1, 2): "2", dots(1, 4): "3", dots(1, 4, 5): "4", dots(1, 5): "5",
    dots(1, 2, 4): "6", dots(1, 2, 4, 5): "7", dots(1, 2, 5): "8", dots(2, 4): "9", dots(2, 4, 5): "0",
}
LATIN = {}
for idx, letter in enumerate("abcdefghij"):
    base_dots = [dots(1), dots(1, 2), dots(1, 4), dots(1, 4, 5), dots(1, 5),
                 dots(1, 2, 4), dots(1, 2, 4, 5), dots(1, 2, 5), dots(2, 4), dots(2, 4, 5)][idx]
    LATIN[base_dots] = letter
for idx, letter in enumerate("klmnopqrst"):
    base_dots = [dots(1), dots(1, 2), dots(1, 4), dots(1, 4, 5), dots(1, 5),
                 dots(1, 2, 4), dots(1, 2, 4, 5), dots(1, 2, 5), dots(2, 4), dots(2, 4, 5)][idx]
    LATIN[base_dots | dots(3)] = letter
for letter, base_dots in zip("uvxyz", [dots(1), dots(1, 2), dots(1, 4), dots(1, 4, 5), dots(1, 5)]):
    LATIN[base_dots | dots(3, 6)] = letter
LATIN[dots(2, 4, 5, 6)] = "w"

VOICED_MARK = dots(5)
SEMI_VOICED_MARK = dots(6)
YOON_MARK = dots(4)
YOON_VOICED_MARK = dots(4, 5)
YOON_SEMI_VOICED_MARK = dots(4, 6)
NUMBER_MARK = dots(3, 4, 5, 6)
LATIN_MARK = dots(5, 6)
CAPITAL_MARK = dots(6)


def raw(cell):
    return chr(0x2800 + cell)


def decode(cells):
    """点字マスの配列（0〜255）を文字列に変換する。"""
    out = []
    i = 0
    mode = None  # None（かな）、"number"、"latin"
    while i < len(cells):
        cell = cells[i] & 0x3F  # 点 7・8 はカーソル表示などの印なので文字判定では外す
        nxt = cells[i + 1] & 0x3F if i + 1 < len(cells) else None
        if cell == 0:
            out.append(" ")
            mode = None
            i += 1
            continue
        if mode == "number":
            if cell in DIGITS:
                out.append(DIGITS[cell]); i += 1; continue
            if cell == dots(2):
                out.append(","); i += 1; continue
            if cell == dots(3, 6):
                mode = None; i += 1; continue
            mode = None
        if mode == "latin":
            if cell == CAPITAL_MARK and nxt in LATIN:
                out.append(LATIN[nxt].upper()); i += 2; continue
            if cell in LATIN:
                out.append(LATIN[cell]); i += 1; continue
            mode = None
        if cell == NUMBER_MARK:
            mode = "number"; i += 1; continue
        if cell == LATIN_MARK and nxt is not None and (nxt in LATIN or nxt == CAPITAL_MARK):
            mode = "latin"; i += 1; continue
        if cell == LATIN_MARK:
            out.append("、"); i += 1; continue
        if cell in (VOICED_MARK, SEMI_VOICED_MARK) and nxt in KANA:
            table = VOICED if cell == VOICED_MARK else SEMI_VOICED
            kana = KANA[nxt]
            out.append(table.get(kana, raw(cells[i]) + kana)); i += 2; continue
        if cell in (YOON_MARK, YOON_VOICED_MARK, YOON_SEMI_VOICED_MARK) and nxt in KANA:
            kana = YOON_ROW.get(KANA[nxt])
            if kana:
                if cell == YOON_VOICED_MARK:
                    kana = VOICED.get(kana[0], kana[0]) + kana[1:]
                elif cell == YOON_SEMI_VOICED_MARK:
                    kana = SEMI_VOICED.get(kana[0], kana[0]) + kana[1:]
                out.append(kana); i += 2; continue
        if cell in KANA:
            out.append(KANA[cell]); i += 1; continue
        out.append(raw(cells[i])); i += 1
    return "".join(out).rstrip()


def decode_hex(text):
    data = bytes.fromhex(text)
    # 先頭 1 バイトは iOS が付ける Report ID (1)
    return decode(list(data[1:]))


if __name__ == "__main__":
    import sys
    for arg in sys.argv[1:]:
        print(decode_hex(arg))
