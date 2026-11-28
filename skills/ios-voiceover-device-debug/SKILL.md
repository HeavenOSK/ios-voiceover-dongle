---
name: ios-voiceover-device-debug
description: M5Stack ATOM Lite（BLE 点字ディスプレイ / BLE キーボード）と xcrun devicectl を組み合わせ、人間が iPhone に触れずに Mac から実機の VoiceOver を操作・観測して不具合の原因を切り分けるスキル。シミュレーターや単体テストでは再現しない iOS 実機固有の VoiceOver 不具合を調査するときに使う。日常の回帰テストには使わない。
---

# iOS 実機 VoiceOver の自動操作・原因切り分け（ATOM Lite ドングル）

人間が iPhone に触れずに、Mac から実機の VoiceOver を操作し、VoiceOver の読み上げ内容（点字出力）とアプリ内ログを突き合わせて比較実験を回すための手順。

**用途の線引き**:
- 実機の iPhone を消耗させないため、日常の回帰テストやリリース前の通し確認には使わない（普段の確認は高速な単体テスト・UI テストで守る）。
- シミュレーターや `XCUIVoiceOverService` では再現しない「実機固有の VoiceOver 不具合」の原因を、条件を変えながら素早く切り分けるときだけ使う。

---

## 1. 全体の構成と 2 つのファームウェアの使い分け

経路は 3 つを組み合わせる。
1. **アプリの起動・ログ回収**: Mac から `xcrun devicectl` で iPhone 上のアプリを起動引数つきで再起動し、アプリ内のログファイルを Mac へコピーする（`sudo` 不要）。
2. **VoiceOver 操作**: Mac から USB シリアル（`/dev/cu.usbserial-*`）経由で ATOM Lite へコマンドを送り、ATOM Lite から Bluetooth（BLE HID）経由で iPhone の VoiceOver を動かす。
3. **VoiceOver 読み上げ観測**: 点字ディスプレイ版ファームウェアのとき、VoiceOver が送ってくる 40 マスの点字データを Mac の `monitor.py` で日本語かなにデコードして記録する。

ATOM Lite（M5Stack、ESP32-PICO-D4）には用途に応じて 2 種類のファームウェアのどちらかを書き込む。BLE の MAC アドレスを変えてあるため、iPhone からは別々の機器として認識される。

- **`vo-braille`（基本はこちらを使う）**:
  - iPhone からは BLE HID 点字ディスプレイ「VO Braille」として見える。
  - 点字コマンド（スペース＋点）で操作でき、**VoiceOver が今読んでいる要素の文字を点字データとして受け取れる**ため、アプリ側を変えずに「今どのボタンにいるか」を確認できる。
  - 注意: 点字ディスプレイ接続中は、`AVSpeechSynthesizer` の発話が点字側へ知らせとして流れるなど、VoiceOver の挙動が一部変わることがある（観測者効果）。
- **`vo-keyboard`（裏取り用）**:
  - iPhone からは Bluetooth キーボード「VO Keys」として見える。
  - VoiceOver のキーボードコマンド（`Control + Option + キー`）で操作する。VoiceOver が何を読んだかは受け取れないため、アプリ側ログの `elementFocusedNotification` で位置を追う。
  - `vo-braille` で見つけた現象や修正が「点字ディスプレイをつないでいない通常の状態でも同じか」を確かめるときだけ一時的に使い、終わったら `vo-braille` に戻す。

---

## 2. 初回セットアップとファームウェア書き込み

### ツールチェーンの準備（macOS）
`HijelHID_BLEKeyboard` と `NimBLE-Arduino` の要件を満たすため、ESP32 Arduino core 3.3.7 以上が使える `arduino-cli` を使う（PlatformIO 公式の ESP32 パッケージは core 2 系までのため使わない。また定番の `ESP32-BLE-Keyboard` は iOS で不安定なため使わない）。

```sh
brew install arduino-cli
arduino-cli config add board_manager.additional_urls https://espressif.github.io/arduino-esp32/package_esp32_index.json
arduino-cli core update-index
```

各ファームウェアの `sketch.yaml` に動作確認済みの版（`esp32:esp32` 3.3.7、`NimBLE-Arduino` 2.5.0、`HijelHID_BLEKeyboard` 0.5.0）が固定されている。ATOM Lite は FTDI チップ内蔵のため macOS でドライバは不要だが、**必ずデータ通信対応の USB-C ケーブル**でつなぐ（充電専用ケーブルでは `/dev/cu.usbserial-*` が出ない）。

### コンパイルと書き込み

```sh
PORT=$(ls /dev/cu.usbserial-* | head -1)

# 点字ディスプレイ版（通常時）
cd firmware/vo-braille
arduino-cli compile --profile atom
arduino-cli upload --profile atom -p "$PORT"

# キーボード版（裏取り時）
cd firmware/vo-keyboard
arduino-cli compile --profile atom
arduino-cli upload --profile atom -p "$PORT"
```

### iPhone とのペアリング（初回のみ人間に依頼する）
ATOM Lite の LED は待ち受け中が青、接続完了で緑になる。

- **`vo-braille` のペアリング**:
  - iPhone の「設定 > アクセシビリティ > VoiceOver > 点字」を開き、一覧に出る「VO Braille」を選んでペアリングしてもらう（接続すると VoiceOver が自動でオンになる）。点字の出力表は「日本語」にしておく。
- **`vo-keyboard` のペアリング**:
  - iPhone の「設定 > Bluetooth」で「VO Keys」を選んでペアリングしてもらう。「設定 > アクセシビリティ > VoiceOver > タイピング > 修飾キー」で `Control + Option` が有効になっていることを確認する。
  - 疎通確認として `python3 scripts/send.py "key vo+k" "sleep 2" "key esc"` を送り、VoiceOver がキーボードヘルプに入って抜けるかを確かめる。

---

## 3. 操作コマンド一覧

### `vo-braille`（常駐モニタ＋片方向コマンド送信）
ターミナル 1 つで `monitor.py` を常駐させ（`HUPCL` を無効化してポートを保持するため、別プロセスから書き込んでも ESP32 が再起動しない）、別プロセスからシリアルデバイスへ直接 `press <組>` を書き込む。

```sh
# バックグラウンド等で常駐させる
python3 -I scripts/monitor.py /tmp/vo-braille.log

# 操作を送る
PORT=$(ls /dev/cu.usbserial-* | head -1)
printf 'press lspace+dot4\n' > "$PORT"
```

よく使う VoiceOver 点字コマンド:
- 前の要素 / 次の要素: `lspace+dot1` / `lspace+dot4`
- 画面の最初の要素 / 最後の要素: `lspace+dot1+dot2+dot3` / `lspace+dot4+dot5+dot6`
- 選択した項目を実行（ダブルタップ相当）: `lspace+dot3+dot6`
- 戻る（2本指でスクラブ相当）: `lspace+dot1+dot2`
- ホーム画面へ: `lspace+dot1+dot2+dot5`
- ローターを前 / 次へ回す: `lspace+dot2+dot3` / `lspace+dot5+dot6`
- ローター項目で上 / 下にスワイプ（値を調整・アクション選択）: `lspace+dot3` / `lspace+dot6`
- ページを左 / 右へスクロール（3本指スワイプ相当）: `lspace+dot2+dot4+dot6` / `lspace+dot1+dot3+dot5`
- 40 マスに収まらない長い文字列の続きを送る（左 / 右パン）: `lspace+dot2` / `lspace+dot5`
- メディアの再生・一時停止: `lspace+dot1+dot5+dot6`

### `vo-keyboard`（`send.py` で送信）
`monitor.py` を止めた状態で `scripts/send.py` を使う。

```sh
python3 scripts/send.py status
python3 scripts/send.py "key vo+end" "sleep 1" "key vo+left" "sleep 1" "key vo+space"
```

よく使う VoiceOver キーボードコマンド（`vo` = `Control + Option`）:
- 次 / 前の要素: `key vo+right` / `key vo+left`
- 最初 / 最後の要素: `key vo+home` / `key vo+end`（※クイックナビの左右矢印同時押し `chord left+right` はファームウェアから送ると左矢印単体として扱われることがあるため、`vo+home` / `vo+end` を使う）
- 実行（ダブルタップ相当）: `key vo+space`
- 2本指でダブルタップ相当: `key vo+minus`
- 戻る（2本指でスクラブ相当）: `key esc`
- ローターの上下操作: `key vo+up` / `key vo+down`
- キーボードヘルプ開始 / 終了: `key vo+k` / `key esc`

---

## 4. 調査対象 iOS アプリ側に入れる最小の仕組み

`sudo log collect --device` はパスワード入力が必要で巨大になるため使わない。代わりに調査対象の iOS アプリに以下の 2 つを入れる。**実機の不具合は Release ビルドで起きることが多いため、調査用の起動引数は `#if DEBUG` で囲まない**（起動引数は App Store の一般利用者からは渡せないため安全に残せる）。

1. **ファイル書き出しイベントログ（例: `-debug-event-log-file`）**:
   - 指定されたらアプリの `Library/Caches/EventLog.txt` に ISO8601 ミリ秒時刻つきでイベントを追記する。
   - **起動ごとにファイルを消さず追記にし、`---- launch <起動引数>` の区切り行を書く**（人間が触って再現した直後に自動スクリプトを回しても、人間の回のログを上書きして消さないため）。
   - `UIAccessibility.elementFocusedNotification` を購読し、フォーカスが移った要素の識別子・ラベルと画面上の `accessibilityFrame` を記録する。
2. **切り分け用の起動引数（1 条件 1 フラグ）**:
   - 疑わしい処理をコード書き換えではなく起動引数で個別に無効化・遅延できるようにする（例: `-debug-no-now-playing`、`-debug-fake-speech`、`-debug-speak-delay 3` など）。ビルドし直さずに条件だけを切り替えられるため、1 周 1 分で比較を回せる。

### `xcrun devicectl` による起動・ログ回収・画面撮影

```sh
DEVICE="iPhone"
BUNDLE_ID="com.example.YourApp"

# 1. 既存プロセスを終了して起動引数つきで起動（必ず `--` の後ろにアプリの引数を置く！）
xcrun devicectl device process launch --terminate-existing --device "$DEVICE" "$BUNDLE_ID" -- -debug-event-log-file $EXTRA_ARGS

# 2. アプリ内コンテナからログファイルを回収（sudo 不要）
xcrun devicectl device copy from --quiet --device "$DEVICE" \
  --domain-type appDataContainer --domain-identifier "$BUNDLE_ID" \
  --source Library/Caches/EventLog.txt --destination ./event.log

# 3. 点字だけでは分からない見た目（選択範囲やメニュー位置など）を確かめるときはスクリーンショットを撮る
xcrun devicectl device capture screenshot --device "$DEVICE" --destination ./screen.png
```

---

## 5. 原因切り分けの進め方（鉄則）

1. **タップする前に必ず今いる要素を確かめる**:
   - 自動スクリプトで `lspace+dot3+dot6` や `vo+space` を送る直前に、点字ログの最新行（例: `サイセイ ボタン`）またはアプリログの最新フォーカス座標が期待どおりかを検査し、違っていたら `abort` で止める。確認せずにタップすると、意図しない削除ボタンやブックマークボタンを押してデータを汚す。
2. **ログの前後関係を睨み続けず、同時に起きている要素を 1 つずつ外す**:
   - ログで直前に起きたイベントが原因とは限らない。起動引数で 1 つだけ要素を外し、現象が消える境界を二分探索のように絞る。
3. **毎回プロセスを起動し直し、1 条件につき最低 3 回、ベースラインと交互に回す**:
   - 「アプリ起動後の最初の 1 回だけ起きる」不具合がある。また 1 回だけたまたま起きないこともあるため、`普段の形 → 条件変更 → 普段の形` と交互に 3 回ずつ回して再現率を見る。
4. **ミリ秒単位の遅延調整に逃げない**:
   - 「何ミリ秒ずらすと直るか」を探し始めたら筋が悪い合図。どのイベント・状態遷移が引き金かを特定し、状態機械やイベント駆動で扱う。
5. **終了時は再生や途中状態を止めてから人間に渡す**:
   - 音声が鳴りっぱなしのまま放置しない。人間には「音や重なり具合、実際の指での使い心地」だけを最後に確かめてもらう。

---

## 6. 実機で踏んだ罠と iOS VoiceOver の既知の挙動（iOS 26 / 27 検証済み）

- **Now Playing 初回遷移による先頭へのフォーカス移動（iOS 26.7.1 で確認）**:
  - アプリのオーディオセッションで音が鳴り、かつ `MPRemoteCommandCenter` に 1 つでもコマンドを登録して新しくロック画面の「再生中のアプリ（Now Playing）」になった約 1 秒後、iOS 側（`MediaRemoteUI` 等）が一瞬フォーカスを取り、VoiceOver が画面変化とみなして**並びの先頭要素へ読む位置を強制リセットする**。起動後の最初の再生（または Now Playing を外した後の最初の再生）だけで起き、無音再生でも起きる。画面の先頭に「フォーカスが当たると再生が止まる要素」を置かない設計にするか、システムによる初回リセットを検知して元のボタンへ戻す。
- **点字ディスプレイに出るもの・出ないもの**:
  - 要素の `accessibilityLabel` と `accessibilityHint` は点字に出るが、**`accessibilityValue` は点字ディスプレイには出ない**。点字ログで確かめたい情報はラベル側に入れる。
  - VoiceOver の一時的な知らせ（`.announcement`）や `AVSpeechSynthesizer` の発話は、前後に全点マス（`⣿`、点 7・8 を除くとかなの「メ」に見える）が付いた形で点字に送られてくる。
  - 1 マス目は常に `⠁`（点 1）が入り、本文は 3 マス目付近から始まる。漢字は VoiceOver が読みのかなに変換して送ってくるため、かな表記（例: `モドル ボタン`）で判定する。
- **点字ディスプレイから届かないジェスチャ**:
  - 点字コマンドの「長押し」（`lspace+dot3+dot6+dot7+dot8`）はアプリのタッチ長押しジェスチャとしては届かない（VoiceOver が要素を再探索するだけ）。文字選択などの途中状態から検証したいときは、その状態を作る調査用起動引数を用意する。
- **調整可能な要素（スライダー等）の操作**:
  - 点字ディスプレイから値を増減するには、先にローターを「値を調整」に合わせてから `lspace+dot3` / `lspace+dot6` を送る（ローターが「アクション」のままだと別操作になる）。
- **ファームウェア切り替え時の再接続不良**:
  - iPhone 側で「電源が入っていない」と出てつながらないときは、シリアルで `clear-bonds` を送り、iPhone 側で「このデバイスの登録を解除」してから ATOM Lite の USB を抜き差しすると再ペアリングできる。
  - また `vo-braille` を切断すると VoiceOver 自体がオフになることがある。アプリログにフォーカス通知が 1 件も出ないときは VoiceOver がオフになっていないか疑う。
- **Mac と iPhone の時計のずれ・通知の混入**:
  - Mac と iPhone のシステム時計は 1〜2 秒ずれていることがある。`monitor.py`（Mac 時刻）とアプリのログ（iPhone 時刻）を突き合わせるときは、共通のイベント（ボタンへフォーカスが移った瞬間など）でオフセットを測ってから秒数を比べる。
  - 実験中に iPhone へ通知が届くと VoiceOver が通知を読み上げて結果が乱れるため、通知や Mac 側の読み上げフックは止めておく。
