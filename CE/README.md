<!--
SPDX-License-Identifier: MIT
Copyright (c) 2026 daizu-coder
-->

# PopGBA

PopGBA is a Game Boy Advance emulator for the **SHARP Brain PW-G5300**
electronic dictionary (Windows CE / ARM), built by wrapping the
**gpSP** (gameplaySP) libretro core in a native Win32 frontend.

## 概要

- SHARP の電子辞書 **Brain PW-G5300**（Windows CE / ARM）向けに、GBA エミュレータ **gpSP**（gameplaySP）の libretro コアをネイティブ Win32 フロントエンドで包んだ移植版です
- 無料・非営利のホームブリュー（自作ソフト）で、ソースコードを同梱しています
- ライセンスは、全体が **GPL-2.0**(上流の gpSP と同じ条件)、自作部分が **MIT** です。詳細は [`LICENSE`](LICENSE)・[`COPYING`](../COPYING)・[`THIRDPARTY_LICENSES.txt`](THIRDPARTY_LICENSES.txt)・[`LICENSING.md`](LICENSING.md) を参照してください
- ゲーム ROM・GBA 実機 BIOS（`gba_bios.bin`）は同梱していません。利用者が合法的に用意したものを使用してください。BIOS を用意しなくても、ゲームは動きます。
- SHARP・任天堂とは一切関係のない非公式のファンプロジェクトです
- gpSP の公式版ではありません。gpSP の作者・メンテナーはこの移植に関わっていないので、不具合はこちらに報告してください

## ダウンロード

ビルド済みの実行ファイルは Releases のページからダウンロードできます。
https://github.com/daizu-coder/PopGBA/releases/latest

## ビルド方法

- ツール
  * cegcc(`arm-mingw32ce-*`、`/opt/cegcc`)— Windows CE / ARM 向けのクロスコンパイラ。製作者は WSL(Windows 上の Linux)でビルドしています
- サブモジュールは使っていません
- 手順
  * `CE/` で `make && make strip` を実行します
  * `CE/AppMain.exe` ができます(依存する DLL は `COREDLL.dll` だけ)
  * エミュレータ本体は、リポジトリ直下の上流 gpSP のソースをそのまま使います

```sh
git clone https://github.com/daizu-coder/PopGBA.git
cd PopGBA/CE
make
make strip
```

## 使用方法

対象は SHARP Brain(PW-G5300)。PC にリムーバブルディスクとして接続し、ドライブ直下に次の構成を作ります(メニュー項目名は機種により異なる場合があります):

```
<ドライブ直下>/
  アプリ/
    <任意のアプリ名>/
      AppMain.exe    ← ビルド生成物をそのまま
      index.din      ← 中身は空でよいダミーファイル
```

- ROM ファイルは SD カード上に置いてください。アプリ内の「ROMを開く」から選べます
  * ファイルを選ぶ画面では、一覧のいちばん上の「<」で1つ上のフォルダに移ります。戻るキーか画面の「X」を押すと、どのフォルダからでもメニューに戻ります
  * 一覧の下の「<<」「>>」を押すと、左右キーと同じく、6行ずつ前・後ろに跳びます。いちばん後ろのページで「>>」を押すと最初のページに、最初のページで「<<」を押すといちばん後ろのページに回り込みます
- ゲーム中は、画面をタップするとメインメニューが出ます
- Video Config の「メインメニューキー」で、ゲーム中にメインメニューを開くキーを選べます(既定は None)。ボタンを押して「Press key (5)」と出ているあいだにキーを押すと割り当てられ、何も押さずに5秒たつと None になります
- Input Config で使っているキーを選ぶと、そのキーはゲームのボタンとしては効かなくなります
- `index.din` をこの名前で置くと、そのフォルダが [追加アプリ・動画] に一覧表示されます
- 設定ファイル `PopGBA.cfg` は、`AppMain.exe` と同じフォルダに作られます。設定ファイルが無いときの既定値は、UI 言語=日本語、デバッグログ=OFF、画面の表示倍率=x2、フレームスキップ=自動・4 です
- フレームスキップは、Video Config の「スキップの方法」で自動 / 手動を選べます
  * 自動(既定): 遅れているときだけフレームを飛ばします。数字(0〜30)は、続けて飛ばしてよいフレームの数の上限です。0 のときはフレームを飛ばしません。設定ファイルが無いときの既定値は 4 です
  * 手動: 遅れているかどうかに関係なく、いつも決まった数(Off・1〜9)だけ飛ばします。たとえば 2 なら、3 フレームに 1 回だけ描きます。決まった間隔で飛ばすので、自動のような速さのムラが無くなり、スクロールなどの動きが一定になります
  * 飛ばすのは画面を描くことだけです。ゲームの計算と音は毎フレーム動くので、計算が間に合わないときは、自動でも手動でも、音が途切れて、ゲームも遅くなります
  * 自動と手動の数字は別々に覚えます。前に Video Config を閉じたことがある場合は、そのとき保存した値が使われます(v1.3.1 までの設定ファイルでは「自動」になります)
- Sound Config のレートの「65536 Hz」(既定)は、エミュレータの本体(コア)が音を作る周波数です。この値では、周波数を変換せずに音を出します。ほかの値を選んでも、コアが作る音の量は変わりません(変換する処理が加わり、ためる音と、音を出す装置に送るデータの量が変わります)。
- `PopGBA_debug.log` は Video Config で「デバッグログを有効にする」を ON にしたときのみ生成されます(既定は OFF)
- セーブデータ(`.srm`)とステートセーブ(`.state`)のファイルは、ROM と同じフォルダに作られます
- BIOS
  * ゲームの ROM と、ゲームボーイアドバンス本体の BIOS（任天堂の著作物）は同梱していません。BIOS を用意しなくても、ゲームは動きます。`AppMain.exe` の中に、オープンソースの BIOS が入っているためです。本物の BIOS を使うときは、ご自身で用意したものを `gba_bios.bin` という名前で置いてください（詳しくは [`LICENSING.md`](LICENSING.md)）
  * 置く場所は `AppMain.exe` と同じフォルダです。そこに無いときは、開いた ROM と同じフォルダも探します
  * 見つからないときや、中身が正しくないときは、オープンソースの BIOS を使います
- ROM ファイル名・ROM を置くフォルダ名・`AppMain.exe` を置くフォルダ名・BIOS を置くフォルダ名は、いずれも日本語を含んでいても開けます

## 対応状況

セーブは、SRAM / フラッシュ / EEPROM に対応しています。

時計(RTC)を使うゲームに対応しています。時計の動作は確かめていません。

次の機能には対応していません：振動、通信ケーブル、ワイヤレスアダプタ、傾きセンサー、光センサー(『ボクらの太陽』など)、ジャイロセンサー(『まわる メイドインワリオ』)、カードeリーダー。

## 動作確認環境

- SHARP Brain PW-G5300

PopGBA を CeOpener や CERestorer から起動すると、PW-G5300 で、終了後に画面が真っ暗になる、または操作を受け付けなくなることがありました。USB ケーブルと電池を抜いてから入れ直すと戻りました。

v1.3.0 までは、PW-SH2 で「Program Memory is Low」(プログラム用のメモリーが足りない)という画面が出ることがありました。画面の下の「Convert some Storage Memory to Program Memory.」を選ぶと、ゲームに戻りました。止まって動かなくなったときは、本体の裏のリセットボタンで戻りました。PW-SH5 で CeOpener から起動したときは、この画面のあと、CeOpener が「Please Wait...」と出たまま起動しなくなったことがありました。本体を SHARP のホームページのアップデートで Ver.2.9 から Ver.3.4 に上げると、CeOpener を起動できるようになりました。

v1.3.1 では、ROM の大きさのぶんだけメモリーを使い、ROM を開くときに 10MB ほど空きを残すようにしました。PW-SH2・PW-SH5 で試した範囲では、CeOpener から起動して大きな ROM に切り替えても、この画面は出ませんでした。メモリーが足りないときは、大きな ROM の一部を SD カードから少しずつ読みながら動きます。このとき、ゲームがときどき少し引っかかることがあります。メモリーがとても少ないときは、「メモリが足りません。PopGBA を起動し直してから開いてください。」と出て、ROM を開きません。

PopGBA は、CeOpener からではなく、電子辞書の追加アプリから起動することをおすすめします。CeOpener から起動するときは、ご自身の責任でお使いください。

## クレジット

- **gpSP（gameplaySP）** GBA エミュレーションコア — 原作者は **Exophase** 氏。GPL-2.0
- **libretro / gpsp** — 上記を libretro 化・保守しているフォーク（**David Guillen Fandos** 氏および libretro チーム）<https://github.com/libretro/gpsp>
- **オープンソースの GBA BIOS**（`open_gba_bios.bin`）— 任天堂の公式 BIOS の代わりとなるもの。**Normmatt** 氏 / **VBA・VBA-M 開発チーム** 製、GPL-2.0
- **ARM 命令エンコードマクロ** — Mono プロジェクトの ARM コードジェネレータ。**Sergey Chaban** 氏 / **Wild West Software**、MIT
- **libretro API** ヘッダ・**libretro-common** の一部 — **The RetroArch team**、MIT
- **Galmuri** ビットマップフォント（メニューの既定の文字）— **Lee Minseo**（quiple）氏、SIL Open Font License 1.1 <https://github.com/quiple/galmuri>
- **東雲（しののめ）16 ドットビットマップフォント** — メインデザイン **古川 泰之** 氏ほか、**The Electronic Font Open Laboratory（/efont/）**。実質パブリックドメイン <https://github.com/code4fukui/shinonome-font>
- **CeGCC** — Windows CE / ARM 向けクロスコンパイラ。**Danny Backx** 氏ほか、モダン版の **Max Kellermann** 氏
- **SHARP Brain homebrew コミュニティ** — 端末固有情報を残してくださった皆さん
- Windows CE フロントエンド（`CE/`）は本プロジェクトで作成

コンポーネントごとの出所とライセンスの詳細は [`THIRDPARTY_LICENSES.txt`](THIRDPARTY_LICENSES.txt) および [`LICENSING.md`](LICENSING.md) を参照してください。

## 制作について

コードとマスコットの絵はAI(Claude)で作りました。製作者はプログラムを読めません。

製作者がしたのは、AI への指示と、実機(PW-G5300)での確認です。アプリが途中で異常終了したときは、例外の内容を記録する [Brain Exception Reporter(BER)](https://github.com/Sgch/ber) を使いました。電源が落ちたときなどは、AI にデバッグ用の記録(ログ)を残す仕組みを作ってもらいました。そのうえで同じ操作をもう一度試し、記録を AI に読んでもらって原因を調べ、直してもらうことを繰り返して作りました。作る中で実機でわかったことは、[NOTES.md](NOTES.md) にまとめています。

マスコットの絵とアイコン(`CE/icon/`)は CC0 1.0(パブリックドメイン)です。アイコンは、Pop シリーズのマスコットをもとに AI(Claude)で作りました。各ライセンスについては、[`LICENSING.md`](LICENSING.md) をご覧ください。

## ライセンス

PopGBA 全体は、上流の gpSP と同じ条件の **GNU General Public License バージョン2(GPL-2.0)** で配布します。本文はリポジトリ直下の [`COPYING`](../COPYING) にあります。

- ソース・バイナリとも再配布できます(GPL の範囲で商用利用もできます)。ライセンスの文と各ファイルの著作権表示は残してください
- バイナリを配るときは、対応するソース一式(このリポジトリ)も入手できるようにしてください
- 改変したものも、全体を GPL で配布してください
- 保証はありません

PopGBA の自作部分(`SPDX-License-Identifier: MIT` と書いてあるファイル)は MIT です([`LICENSE`](LICENSE) の2節)。バイナリを配るときは、[`THIRDPARTY_LICENSES.txt`](THIRDPARTY_LICENSES.txt) も一緒に配ってください。同梱コンポーネントは GPL-2.0・MIT・SIL OFL 1.1・CC0 1.0・実質パブリックドメインのいずれかで、非営利限定の条項を持つものは含まれません。

## 商標・免責

PopGBA は非公式のファンプロジェクトです。シャープ株式会社および任天堂とは一切関係がなく、許諾・後援・承認も受けていません。

- 「SHARP」「Brain」はシャープ株式会社の商標です。
- 「Game Boy Advance」「ゲームボーイアドバンス」「Nintendo」「任天堂」は任天堂の商標です。
