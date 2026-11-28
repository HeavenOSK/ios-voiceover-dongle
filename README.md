# ios-voiceover-dongle

M5Stack ATOM Lite（ESP32-PICO-D4）を **BLE の仮想点字ディスプレイ（40 マス）** または **BLE キーボード** に仕立て、人間が iPhone に触れずに Mac（Claude Code 等の AI エージェント）から実機の VoiceOver を操作・観測するためのファームウェア、補助スクリプト、および Claude Code 用スキル一式です。

- シミュレーターや `XCUIVoiceOverService`、iPhone ミラーリングでは再現・操作できない **iOS 実機固有の VoiceOver 不具合** を、1 周 1 分ほどの自動実験で切り分けるために作りました。
- 点字ディスプレイ版（`vo-braille`）を使うと、VoiceOver の操作を送れるだけでなく、**VoiceOver が今読んでいる要素の文字列が iPhone から点字データとして送られてくる**ため、アプリ側を改造しなくても「今どのボタンにフォーカスがあるか」を Mac 側で文字として確認できます。

## 必要な機材

- **M5Stack ATOM Lite**（ESP32-PICO-D4 搭載）× 1 台
  - 例: [秋月電子通商 M5Stack ATOM Lite](https://akizukidenshi.com/catalog/g/g117209/)
  - USB シリアル変換が FTDI のため、macOS にドライバ不要で `/dev/cu.usbserial-*` として認識されます。
- **データ通信対応の USB-C ケーブル** × 1 本（充電専用ケーブルではシリアルポートが出ません）
- **Mac**（`arduino-cli`、Python 3 標準ライブラリ、Xcode 15 以降の `xcrun devicectl`）
- **実機の iPhone**（iOS 26.7.1 で検証済み）

## ディレクトリ構成

- `firmware/vo-braille/`: BLE HID Braille（Usage Page `0x41`、40 マス）の点字ディスプレイになるファームウェア。HUTRR78 の見本ディスクリプタの誤記を修正し、iOS 標準の点字ディスプレイ設定から「VO Braille」として認識されます。
- `firmware/vo-keyboard/`: BLE キーボード「VO Keys」になるファームウェア。点字ディスプレイ接続による挙動変化（観測者効果）がないかを、点字ディスプレイなしの条件で裏取りするときに使います。
- `scripts/braille.py`: iOS から届く 41 バイトの点字レポートを日本語（かな・数字・英字）にデコードするモジュール（外部パッケージ不要）。
- `scripts/monitor.py`: シリアルポートを `HUPCL` 無効（切断時リセット防止）で開いたまま保持し、受信した点字をかなに変換して時刻付きでログに追記する常駐スクリプト。
- `scripts/send.py`: `vo-keyboard` 等へシリアル経由で 1 行ずつコマンドを送るスクリプト。
- `skills/ios-voiceover-device-debug/SKILL.md`: **Claude Code 用のスキル**。自分の iOS プロジェクトの `.claude/skills/` にコピーするだけで、AI エージェントが書き込み・ペアリング案内・アプリ側ログ設計・`devicectl` による比較実験ループを自走できるように手順とハマりどころをまとめています。

## クイックスタート

### 1. ツールチェーンの準備

```sh
brew install arduino-cli
arduino-cli config add board_manager.additional_urls https://espressif.github.io/arduino-esp32/package_esp32_index.json
arduino-cli core update-index
```

### 2. ファームウェアの書き込み（まずは点字ディスプレイ版）

ATOM Lite を Mac に USB-C でつなぎ、以下を実行します（初回コンパイル時に `sketch.yaml` に固定された `esp32:esp32` 3.3.7 とライブラリが自動で入ります）。

```sh
PORT=$(ls /dev/cu.usbserial-* | head -1)
cd firmware/vo-braille
arduino-cli compile --profile atom
arduino-cli upload --profile atom -p "$PORT"
```

### 3. iPhone とのペアリング

1. iPhone の **設定 > アクセシビリティ > VoiceOver > 点字** を開きます。
2. 一覧に表示される **「VO Braille」** をタップしてペアリングします（つながると ATOM Lite の LED が青から緑に変わり、VoiceOver がオンになります）。
3. 同じ画面の「出力」の点字表が **日本語** になっていることを確認します。

### 4. 読み上げの受信と操作の送信

1 つ目のターミナルでモニタを動かします。

```sh
python3 -I scripts/monitor.py /tmp/vo-braille.log
```

別のターミナルからログを眺めつつ、コマンドを送ります。

```sh
PORT=$(ls /dev/cu.usbserial-* | head -1)
# 次の要素へ移動（1本指の右スワイプ相当）
printf 'press lspace+dot4\n' > "$PORT"
# 選択中の項目を実行（ダブルタップ相当）
printf 'press lspace+dot3+dot6\n' > "$PORT"
```

`/tmp/vo-braille.log` に `15:30:12.345 braille モドル ボタン` のように、VoiceOver が読んでいる要素がリアルタイムで記録されます。

### 5. Claude Code で使う

自分の iOS アプリのリポジトリにスキルをコピーします。

```sh
mkdir -p <your-ios-repo>/.claude/skills
cp -R skills/ios-voiceover-device-debug <your-ios-repo>/.claude/skills/
```

あとは Claude Code に「`ios-voiceover-device-debug` スキルを使って、実機の VoiceOver で起きている〇〇の不具合を切り分けて」と依頼すれば、アプリ側の最小ファイルログ追加から `xcrun devicectl` と連携した比較実験まで進められます。詳しいコマンド一覧や既知の罠は `skills/ios-voiceover-device-debug/SKILL.md` を参照してください。
