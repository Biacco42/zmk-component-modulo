# zmk-component-modulo

modulo dev board（Raytac MDBT53-1M／nRF5340）の、Zephyr と [ZMK](https://zmk.dev/) 用のボード定義です。ZMK のモジュールとして、キーボードの zmk-config から使います。

- バージョン: 1.0.0
- 対象: modulo dev board Rev 0.3
- 状態: Rev 0.3 の実機で、USB と BLE でのキー入力、RGB LED、ブートローダへの入り方、単3電池 1 本と 2 本での起動を確認しました。電池の残量の値とカットオフは、まだ確かめていません。
- ZMK の `main`（Zephyr 4.1、Hardware Model v2）が必要です。ZMK v0.3 以前（Zephyr 3.5）では使えません。

## 中身

```
.
├── .github/workflows/
│   ├── build-user-config.yml        # キーボードの zmk-config から呼ぶ、ビルド用のワークフロー
│   └── test.yml                     # このリポジトリの CI
├── boards/
│   ├── biacco42/modulo_dev_board/   # ボード定義
│   └── interconnects/modulo/        # 外周パッド（インターコネクト）の説明（ZMK のメタデータ）
├── drivers/led/modulo_indicator/    # 基板の RGB LED での状態表示
├── drivers/sensor/modulo_battery/   # 電池の計測とカットオフ
├── dts/bindings/                    # 外周パッドのネクサスノード、電池、状態表示のバインディング
├── scripts/build-uf2.sh             # ZMK と BLE コントローラをビルドして 1 つの UF2 にまとめる
├── tests/                           # 動作確認用のシールドと CI のビルド設定、電池の計算のテスト（キーボードには使わない）
└── zephyr/module.yml
```

## ボードターゲット

| ターゲット | 用途 |
|---|---|
| `modulo_dev_board/nrf5340/cpuapp/zmk` | ZMK（app core） |
| `modulo_dev_board/nrf5340/cpuapp` | Zephyr のサンプルなど |
| `modulo_dev_board/nrf5340/cpunet` | net core（BLE コントローラ `hci_ipc`） |

- リビジョンは `0.3.0` だけで、省略するとこれになります（`modulo_dev_board@0.3.0/...` とも書けます）。
- ボード定義に入っているのは、基板に載っているもの（レギュレータ、32.768 kHz 水晶、USB、RGB LED、電池の計測）だけです。キーマトリクスなどはキーボードごとのシールドに書きます。

## 外周パッドの指定

シールドからは、外周パッドを **辺とパッド番号** で指定します。番号は利用ガイドのパッド名（L1〜L5、B1〜B15、R1〜R6）と同じです。キーボード基板はパッドの位置で配線するので、シールドもパッドの位置で書いておけば、基板のリビジョンで裏の GPIO が変わってもそのまま使えます。

```dts
col-gpios = <&modulo_b 4 GPIO_ACTIVE_HIGH>;                     /* パッド B4 */
row-gpios = <&modulo_l 2 (GPIO_ACTIVE_HIGH | GPIO_PULL_DOWN)>;  /* パッド L2 */
```

| 辺 | ノード | パッド → GPIO |
|---|---|---|
| 左（上から） | `&modulo_l` | L1 RESET、L2 P0.24、L3 P0.18、L4 P0.07（AIN3）、L5 P1.05 |
| 下（左から） | `&modulo_b` | B1 GND、B2 P0.17、B3 P0.16、B4 P0.14、B5 P0.08、B6 P1.03、B7 P1.02、B8 P0.06（AIN2）、B9 P0.04（AIN0）、B10 P1.00、B11 P1.15、B12 P1.14、B13 P1.13、B14 3V3、B15 GND |
| 右（上から） | `&modulo_r` | R1 P0.29、R2 P1.07、R3 GND、R4 P1.09、R5 P0.11、R6 BAT+ |

- GPIO のないパッド（RESET、GND、3V3、BAT+）は指定できません。
- 決まった I2C／SPI／UART のピンはありません。どの GPIO にも割り当てられるので、シールドで周辺機能を有効にし、pinctrl でピンを決めます。
- nRF5340 の app core では、UARTE／SPIM／TWIM などの 0〜3 番が同じ ID を共有します（例: `uart0` と `i2c0` は同時に使えません）。基板の RGB LED は 4 番（SPIM4）を使うので、0〜3 番はすべてキーボード側で使えます。
- アナログ入力に使えるのは L4（AIN3）、B8（AIN2）、B9（AIN0）です。

## 基板の RGB LED

基板の RGB LED（WS2812B、1 個）は、ZMK の状態を表示する専用の LED です。キーでは操作できません。

| 状態 | 表示 |
|---|---|
| 起動したとき | 白で数秒点灯 |
| Bluetooth の接続待ち | 水色で点滅（つながるまで続く） |
| Bluetooth がつながったとき | 水色で数秒点灯 |
| 電池の残量が 20% 未満のとき（USB につないでいないとき） | オレンジで 30 秒ごとに 1 回点灯 |

- どの表示も、明るさが滑らかに変わります。それ以外のときは消灯します。
- USB で使っている間は、接続待ちの点滅をしません。`&out OUT_BLE` などで出力先に Bluetooth を選ぶと点滅します。
- 分割キーボードで、ホストにつながらない側は、もう片方との接続を表示します。
- 接続待ちの点滅は電池を使います。電池で使うキーボードでは `CONFIG_ZMK_SLEEP=y` をおすすめします。しばらくキーを押さないとスリープに入り、LED も消えます。
- 明るさは `CONFIG_MODULO_INDICATOR_BRIGHTNESS`（%、既定は 100）、電池の表示を始める残量は `CONFIG_MODULO_INDICATOR_BATTERY_LOW`（%、既定は 20）で変えられます。

この LED（`onboard_rgb`）を `zmk,underglow` に指定すると、ビルドエラーになります。キーボードに別の LED を載せれば、ZMK のアンダーグローはその LED で使えます。基板には外部電源の制御（`ext-power`）がないので、ボード定義で `CONFIG_ZMK_RGB_UNDERGLOW_EXT_POWER=n` にしてあります。

## 電池

基板の電池の計測回路（VBAT の 1/2 を P0.25/AIN4 に入力し、P1.04 で分圧回路を ON/OFF）を読むドライバ `modulo_battery` が入っています。基板には過放電の保護回路がないので、このドライバが電池の **カットオフ**（System OFF）を行います。

電池ホルダーのあるキーボードでは、シールドに電池全体（直列の合計）の電圧を 2 つ書きます。電池が何本かはキーボードで決まるので、自動では判定しません。

```dts
&modulo_battery {
	full-millivolt = <3000>;    /* 100 %（2 本: 1 本あたり 1.5 V） */
	cutoff-millivolt = <2000>;  /* 0 %、これを下回ると電源を切る（1 本あたり 1.0 V） */
};
```

| 電池 | `full-millivolt` | `cutoff-millivolt` |
|---|---|---|
| 単3形 1 本（NiMH・アルカリ） | 1500 | 1000 |
| 単3形 2 本直列（NiMH・アルカリ） | 3000 | 2000 |

- 残量は、`cutoff-millivolt` を 0 %、`full-millivolt` を 100 % として直線で計算します（簡易的な値です）。ZMK の電池残量の報告（BLE の Battery Service）にそのまま使われます。
- 電圧は 60 秒ごとに測ります。分圧回路を ON にしてから 60 ms 待って測るので、キー入力の処理を止めることはありません。
- `cutoff-millivolt` を下回る値が 3 回続くと、電源を切ります（System OFF）。低いあいだは 10 秒ごとに測り直します。USB をつないでいるあいだは切りません。
- 起動時にも最初に測り、電池が `cutoff-millivolt` を下回っていれば、すぐに電源を切ります（キー入力などで起きたときも同じ）。起動時に切った場合は、リセット、USB の接続、電池の交換でしか起動しません。
- System OFF のあいだも昇圧回路は動いたままなので、数 µA 流れ続けます。カットオフしたら電池を外すか交換してください。
- ZMK の soft off（`CONFIG_ZMK_PM_SOFT_OFF`）を使っている場合、動作中のカットオフはそれを使って各デバイスを止めてから電源を切ります。

電池ホルダーのないキーボードは何も書かなくてかまいません。電池がないと VBAT はほぼ 0 V になり、0.5 V 未満は「電池なし（USB 給電）」として、残量は 100 % と報告し、カットオフもしません。

**電池がつながっているのに電圧が書かれていない場合は設定ミスとして扱い、残量を 0 % と報告して、USB をつないでいなければ電源を切ります**（電池では動きません）。片方の電圧だけを書いた場合は、ビルドエラーになります。

設定（`Kconfig`）:

| 設定 | 既定 | 内容 |
|---|---|---|
| `CONFIG_MODULO_BATTERY_INTERVAL_SEC` | 60 | 測る間隔（秒） |
| `CONFIG_MODULO_BATTERY_CUTOFF` | y | カットオフする。試験のとき以外は無効にしないでください |
| `CONFIG_MODULO_BATTERY_CUTOFF_CONFIRMATIONS` | 3 | 何回続けて下回ったら切るか |
| `CONFIG_MODULO_BATTERY_CUTOFF_RECHECK_SEC` | 10 | 低いあいだに測り直す間隔（秒） |

## 使い方

キーボードの zmk-config の `config/west.yml` に、このモジュールを追加します（リポジトリは今は非公開です）。

```yaml
manifest:
  remotes:
    - name: zmkfirmware
      url-base: https://github.com/zmkfirmware
    - name: biacco42
      url-base: https://github.com/Biacco42
  projects:
    - name: zmk
      remote: zmkfirmware
      revision: main
      import: app/west.yml
    - name: zmk-component-modulo
      remote: biacco42
      revision: v1.0.0
  self:
    path: config
```

## ビルド

modulo dev board には、app core の ZMK と net core の BLE コントローラ（Zephyr の `hci_ipc`）をまとめた 1 つの UF2 を書き込みます。ブートローダだけの基板に ZMK だけの UF2 を書くと、BLE コントローラがないので Bluetooth が動きません。BLE コントローラはビルド済みのものを使わず、ZMK と同じ Zephyr から毎回ビルドします。

### GitHub Actions

キーボードの zmk-config の `.github/workflows/build.yml` で、ZMK のワークフローの代わりに、このモジュールのワークフローを呼びます。入力と `build.yaml` の書き方は ZMK のものと同じです。

```yaml
name: Build ZMK firmware
on: [push, pull_request, workflow_dispatch]

jobs:
  build:
    uses: Biacco42/zmk-component-modulo/.github/workflows/build-user-config.yml@v1.0.0
```

- `build.yaml` の `board` が `modulo_dev_board` のものは、BLE コントローラもビルドして、両方をまとめた UF2 だけを出力します（例: `<シールド>-modulo_dev_board_nrf5340_cpuapp_zmk-zmk.uf2`）。名前は ZMK と同じ決め方で、`artifact-name` で変えられます。
- ほかのボード（ドングルなど）は、ZMK のワークフローと同じようにビルドします。
- ワークフローの版（`@v1.0.0`）と、`config/west.yml` に書いたこのモジュールの `revision` はそろえてください。
- このリポジトリが公開されるまでは、ほかのリポジトリの CI からは使えません（west が非公開のモジュールを取得できないため）。

このリポジトリの CI（`test.yml`）は、プルリクエストのたびに、電池の計算のテストと、動作確認用のシールドのビルドを、このワークフローで行います。

### ローカル（dev container）

ZMK の dev container の中で:

```sh
/workspaces/zmk-modules/zmk-component-modulo/scripts/build-uf2.sh \
  -s <シールド> -c <zmk-config の config ディレクトリ> -m <キーボードのリポジトリ>
```

- 分割キーボードは `-s <左> -s <右>` のように並べます。`hci_ipc` は 1 回だけビルドして、それぞれにまとめます。
- できあがった `build/<シールド>.uf2` を、ブートローダのドライブ `MODULOBOOT` にコピーします。
- ブートローダへは、リセットスイッチを 2 回押す（LED が紫の間に 2 回目）か、ZMK の `&bootloader` で入ります。

動作確認用のシールド（ブレッドボードの 2x2 マトリクス。パッド B2〜B5）は次のようにビルドします。

```sh
cd /workspaces/zmk-modules/zmk-component-modulo
scripts/build-uf2.sh -s modulo_test_2x2 -m tests
```

起動すると、基板の LED が数秒間、白く点灯します。

### Zephyr のサンプル

基板には UART のピンがなく、SWD のパッドもキーボード基板に実装すると隠れるので、コンソールは USB（`cdc-acm-console` スニペット）を使います。

```sh
cd /workspaces/zmk
west build -b modulo_dev_board/nrf5340/cpuapp -S cdc-acm-console zephyr/samples/hello_world -- \
  -DZEPHYR_EXTRA_MODULES=/workspaces/zmk-modules/zmk-component-modulo
west flash -r uf2   # MODULOBOOT ドライブにコピー（Board-ID で基板を選ぶ）
```

`BOARD_ROOT` ではなくモジュールとして追加してください。ボード定義だけを使うと、電池のドライバが入らず、カットオフが行われません。Zephyr のサンプルでも、電池で動かす場合は電池のノードに電圧を書く必要があります（書かないと、電池では起動しません）。

## まだできないこと

- **電池の実機での確認**: 計測の値、カットオフ、カットオフ後の起動のしかた（キー入力や USB の接続で起きるか）は、Rev 0.3 の実機でまだ確かめていません。電池 1 本で残量が減ったときに LED を暗くする処理もありません。
- ビルドすると ZMK 本体から `warning: Deprecated symbol KSCAN is enabled.` が出ますが、ZMK の `main` で共通の警告で、このボード定義のものではありません。

## ブートローダとの取り決め

この基板には、UF2 ブートローダ（app core と net core の両方）が書き込まれています。ボード定義はその取り決めに従っています。

| 項目 | 内容 |
|---|---|
| app core のアプリ | `0x00010000`–`0x000BFFFF`（設定の保存領域を含む）。RAM は `0x20002000` から |
| net core のアプリ | `0x01004000`–`0x0103FFFF` |
| UF2 | ファミリー ID `0xf795f387`、絶対アドレス |
| ブートローダへの要求 | `GPREGRET[0]` に `0x57` を書いてソフトリセット（ZMK の `&bootloader`） |

## ライセンス

[Apache License 2.0](LICENSE)。ボード定義の一部は Zephyr の `boards/nordic/nrf5340dk` と `boards/raytac/mdbt53_db_40`（Nordic Semiconductor ASA、Apache-2.0）をもとにしています。
