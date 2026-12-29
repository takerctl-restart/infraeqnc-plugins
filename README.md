# infraeqnc-plugins

無料で配布している VST3 プラグイン（Windows 64 bit）と、ダウンロード前に自分の音源で試せるデモサイトのソースです。

| プラグイン | 内容 |
|---|---|
| WideChorus | モノラルの音を、左右どちらにも寄せずに広げるワイドナーとコーラス |
| RelativeComp | 別のトラックとの音量差をもとに、帯域ごとに押さえたり持ち上げたりするコンプレッサー |
| FineTune | 基準ピッチと平均律の段、セントで指定する、長さとタイミングを変えないピッチシフター |
| SpacePan | 頭と部屋の音の伝わり方をまねて、音源の位置と響きを決めるパン兼リバーブ |
| ClearDrive | 帯域ごとに歪ませ、キャビネットの特性も組み込んだエレキギター用の歪みエフェクター |
| TuneSampler | SFZ、SoundFont、DecentSampler の音源を同じ画面で鳴らし、音律も変えられるサンプラー |
| PlainReverb | 癖のない響きのリバーブ。小さな部屋から、現実にはない広さまで響かせます |
| PlainDelay | 左右交互にも繰り返せるディレイ。曲のテンポに合わせた長さで、澄んだ音からテープの音まで選べます |
| PlainEQ | グラフに点を置いて音色を整える EQ。大きいときだけ効かせることも、中央と左右の広がりを分けて直すこともできます |

ビルド済みの zip は [Releases](../../releases) から入手できます。

## 構成

```
plugins/<Name>/Source/<Name>DSP.h   音の処理（JUCE に依存しない C++。VST3 とデモの両方で使う）
plugins/<Name>/Source/dsp/          SpacePan、ClearDrive、PlainReverb、PlainDelay、PlainEQ の音の処理（同じく JUCE に依存しない）
plugins/TuneSampler/Source/Player.*  音源の読み込みと演奏（sfizz と JUCE の一部を使う。VST3 とデモの両方で使う）
plugins/<Name>/Source/Plugin*.cpp   JUCE のプラグイン本体と画面
plugins/<Name>/Tests/               DSP の数値テストと、スナップショット画像を作る道具
shared/infraeqnc/                   infraeqnc のプラグインに共通の見た目（LookAndFeel）、ベクトルスコープ、値の入力
shared/Tests/                       値の入力の検査。C++ とデモの JavaScript が同じ例（value-text-cases.json）で確かめる
cmake/Vst3Package.cmake             VST3 バンドルを zip にまとめる
tools/make-key-sample.py            RelativeComp のデモで使う相手役（ドラム）の見本を合成する
tools/make-og.mjs                   SNS で共有したときの画像（site/assets/og）とアイコンの PNG を Edge で描く。shots の画像を変えたら実行する
site/                               デモサイト（静的なファイルだけで動く）
site/assets/ui-<name>.js            独自の画面を持つプラグインのデモ画面（manifest.json の ui で読み込む）
wasm/                               DSP を WebAssembly に変換するラッパーとスクリプト
site/tunesampler/                   TuneSampler のデモの画面とスクリプト、見本の音源
wasm/tunesampler/                   TuneSampler を WebAssembly に変換する CMake の設定
tools/pack-demo-instruments.py      TuneSampler のデモの見本の音源を、原作（CC0）から縮めて作る
docs/adr/                           設計の判断の記録
```

デモの音は、プラグインと同じ `*DSP.h` や `Source/dsp` を WebAssembly に変換したものが出しています。ブラウザ用に書き直した近似ではありません。TuneSampler だけは sfizz と JUCE の一部を使うので、専用の CMake の設定で変換します。sfizz と JUCE をブラウザの中で動かすための小さな変更は `wasm/tunesampler/patch.cmake` にあります。壊れた音源や悪意のある音源を開いても DAW ごと落ちないようにする sfizz への変更は `cmake/PatchSfizz.cmake` にあり、プラグインとデモの両方に当てています。

デモの画面の色は `site/assets/style.css` の `--ix-*` で、`shared/infraeqnc/InfraeqncLookAndFeel.h` と同じ値にそろえています。片方を変えたら、もう片方も合わせてください。

## ビルド

必要なもの：Visual Studio 2022（C++）、CMake 3.24 以上。JUCE 8.0.15 は初回の構成で自動的に取得します。

```
cmake --preset default
cmake --build --preset release
ctest --preset release
```

zip は `build/dist/` に出ます。出力先は `VST3_ZIP_DIR` で変えられます（手元の設定は `CMakeUserPresets.json` に書くと Git に入りません）。

### デモサイト

```
bash wasm/build.sh                 # DSP を site/<name>/<name>.wasm に変換（Emscripten と CMake が必要）
python -m http.server 8741 --directory site
```

`http://localhost:8741/` を開きます。AudioWorklet を使うため、`file://` では動きません。`site/_headers` のヘッダー（CSP など）も付けて確かめるときは、`python tools/serve_with_headers.py 8743` を使います。

WebAssembly と、同じ DSP を普通の C++ でビルドしたものの出力が一致するかは、次で確かめます。

```
cmake -S wasm/equiv -B build-equiv
cmake --build build-equiv --config Release
node wasm/equiv/check.mjs build-equiv
node wasm/equiv/tunesampler.mjs    # TuneSampler は、作った音源を鳴らして高さや音量を確かめる
```

## 配信と公開

GitHub Actions で自動で行います。

| 流れ | いつ | すること |
|---|---|---|
| `.github/workflows/site.yml` | push のたびと、リリースを公開したとき | WebAssembly を作り、上の一致の検査を通してから Cloudflare Workers へ送る。`main` は本番、ほかのブランチはプレビュー用の URL。送る前に、プラグインごとに最新リリースの版番号と SHA-256 と大きさを `tools/fill-release.mjs` でページに書き込む |
| `.github/workflows/release.yml` | `widechorus-v1.2.3` のように、プラグイン名と版のタグを push したとき | そのプラグインだけを Windows でビルドし、テストと pluginval を通してから、zip と `SHA256SUMS.txt` を GitHub Releases の下書きに載せる。版はプラグインごとに付ける。リポジトリが公開されているときは、zip にビルドの来歴の証明も付ける |

ページの `{{dl:widechorus}}` や `{{sha:WideChorus-{{version:widechorus}}.zip}}` のような箇所は、この書き込みで埋まります。手元でページを見るときは、`site` を写した先で `node tools/fill-release.mjs <写した先>` を実行してください。リリースを渡さなければ、リリースに関わる部分は消え、ダウンロードの行き先は Releases の一覧になります。

Cloudflare の設定は `wrangler.jsonc` です。配信のしくみを選んだ理由は [ADR 0001](docs/adr/0001-static-hosting.md) にあります。

## ライセンス

配布しているプラグイン（zip の中の `.vst3`）は [GNU AGPLv3](https://www.gnu.org/licenses/agpl-3.0.html) です。[JUCE](https://juce.com/) を AGPLv3 のもとで使ってビルドしているためです。zip には AGPLv3 の全文（`COPYING.txt`）と、対応するソースの場所（その版のタグと JUCE の版）を入れています。

このリポジトリのコードは [MIT License](LICENSE) です。MIT のコードは AGPLv3 の作品に組み込めるので、プラグインのソースとしてもそのまま使えます。

- 改変したプラグインを配る場合は、AGPLv3 に従ってソースを公開してください。JUCE の商用ライセンスを持っている場合は、そちらの条件でも配れます。
- プラグインに含まれる JUCE の部品（zlib、libpng、jpeglib、HarfBuzz、SheenBidi）と VST3 SDK のライセンスは、ビルドのときに JUCE から集めて zip の `THIRD_PARTY_NOTICES.txt` に書き出します（`cmake/Vst3Package.cmake`）。TuneSampler に含まれる sfizz とその部品の分は `cmake/SfizzNotices.cmake` が集めます。
- TuneSampler のデモの見本の音源は Karoryfer Lecolds の [War Tuba](https://github.com/sfzinstruments/karoryfer.war-tuba) と [Shinyguitar](https://github.com/sfzinstruments/karoryfer.shinyguitar) から作ったもので、どちらも CC0 です。
- VST は Steinberg Media Technologies GmbH の登録商標です。
