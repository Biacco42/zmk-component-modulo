# zmk-component-modulo

modulo dev board を [ZMK](https://zmk.dev/) で使うためのモジュールです。

- 対象: modulo dev board Rev 1.0（ボードのリビジョンは `1.0.0`）
- ZMK は、下の `west.yml` の例にあるコミット（2026-11-28 の `main`、Zephyr 4.1）で確認しています。v0.3 以前では使えません。
- [利用ガイド](https://biacco42.github.io/modulo-dev-board-guide/): ピン配置、パッドの寸法図、キーボード基板の設計、電源と電池
- [販売ページ（BOOTH）](https://biacco42.booth.pm/items/9563781)

## 使い方

zmk-config の次の 3 つのファイルを書き換えます。

`config/west.yml` に、このモジュールを追加します。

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
      revision: 08a86e6690e06399334f8f52eca558ff12a09fbd
      import: app/west.yml
    - name: zmk-component-modulo
      remote: biacco42
      revision: v1.0.1
  self:
    path: config
```

ZMK の `revision` は `main` にしないでください。ZMK 側の変更で、急にビルドできなくなることがあります。

`build.yaml` で、ボードに `modulo_dev_board/nrf5340/cpuapp/zmk` を指定します。

```yaml
include:
  - board: modulo_dev_board/nrf5340/cpuapp/zmk
    shield: my_keyboard
```

`.github/workflows/build.yml` で、このモジュールのワークフローを使います。ZMK 標準のワークフローで作ったファームウェアでは、Bluetooth が動きません。

```yaml
jobs:
  build:
    uses: Biacco42/zmk-component-modulo/.github/workflows/build-user-config.yml@v1.0.1
```

バージョンを上げるときは、`west.yml` と `build.yml` の `v1.0.1` を両方とも変えてください。ZMK の `revision` も、そのバージョンの README の例に合わせてください。

## 書き込み

1. リセットスイッチを 2 回押します。LED が紫に光っている間に 2 回目を押してください。ZMK の `&bootloader` でも同じです。
2. `MODULOBOOT` ドライブに、ビルドした UF2 ファイルをコピーします。

| 書き込みモードの LED | 意味 |
|---|---|
| 緑 | 書き込みできます |
| 黄 | USB がつながっていません |
| オレンジ・青の点滅 | 書き込み中です。USB を抜かないでください |
| 赤の速い点滅 | 書き込みに失敗しました |

## パッド

シールドでは、パッドを辺と番号で指定します。

```dts
col-gpios = <&modulo_b 4 GPIO_ACTIVE_HIGH>;                     /* パッド B4 */
row-gpios = <&modulo_l 2 (GPIO_ACTIVE_HIGH | GPIO_PULL_DOWN)>;  /* パッド L2 */
```

| 辺 | ノード | パッド |
|---|---|---|
| 左（上から） | `&modulo_l` | L1 RESET、L2 P0.24、L3 P0.18、L4 P0.07（AIN3）、L5 P1.05 |
| 下（左から） | `&modulo_b` | B1 GND、B2 P0.17、B3 P0.16、B4 P0.14、B5 P0.08、B6 P1.03、B7 P1.02、B8 P0.06（AIN2）、B9 P0.04（AIN0）、B10 P1.00、B11 P1.15、B12 P1.14、B13 P1.13、B14 3V3、B15 GND |
| 右（上から） | `&modulo_r` | R1 P0.29、R2 P1.07、R3 GND、R4 P1.09、R5 P0.11、R6 BAT+ |

I2C、SPI、UART は 0〜3 番を使えます。同じ番号のものは同時に使えません（例: `i2c0` と `uart0`）。

## 電池

電池を使うキーボードでは、シールドに電池の電圧を書きます。書かないと、電池では動きません。

```dts
&modulo_battery {
	full-millivolt = <2600>;
	cutoff-millivolt = <2000>;
};
```

| 電池（ニッケル水素・アルカリ） | `full-millivolt` | `cutoff-millivolt` |
|---|---|---|
| 1 本 | 1300 | 1000 |
| 2 本直列 | 2600 | 2000 |

- 残量は、`cutoff-millivolt` を 0%、`full-millivolt` を 100% として計算した目安です。
- `cutoff-millivolt` を下回ると、過放電を防ぐために電源が切れます。切れたあとも電池をわずかに使うので、電池を外すか交換してください。

## LED

基板の LED は、キーボードの状態を表示します。

| LED | 状態 |
|---|---|
| 白で数秒点灯 | 起動した |
| 水色で点滅 | Bluetooth の接続待ち |
| 水色で数秒点灯 | Bluetooth がつながった |
| オレンジで 30 秒ごとに点灯 | 電池の残量が 20% 未満 |

- 分割キーボードのペリフェラル側では、セントラル側との接続を表示します。
- USB で使っている間は、出力先に Bluetooth を選んだときだけ、接続待ちを表示します。電池の残量は表示しません。
- 接続待ちの点滅は電池を使います。電池を使うキーボードでは、`CONFIG_ZMK_SLEEP=y` をおすすめします。
- 明るさは `CONFIG_MODULO_INDICATOR_BRIGHTNESS`（1〜100%、既定は 100）で変えられます。
- 基板の LED は、アンダーグローには使えません。

## 手元でのビルド

ZMK の dev container では、このリポジトリを `/workspaces/zmk-modules` に置いて、次のスクリプトでビルドします。

```sh
/workspaces/zmk-modules/zmk-component-modulo/scripts/build-uf2.sh \
  -s <シールド> -c <zmk-config の config ディレクトリ>
```

シールドが別のモジュールにある場合は、`-m <モジュールのディレクトリ>` を付けます。UF2 ファイルは、実行したディレクトリの `build/<シールド>.uf2` にできます。

## Zephyr での利用

ボードには `modulo_dev_board/nrf5340/cpuapp` を指定します。コンソールは USB を使います。

```sh
west build -b modulo_dev_board/nrf5340/cpuapp -S cdc-acm-console zephyr/samples/hello_world -- \
  -DZEPHYR_EXTRA_MODULES=<このリポジトリのディレクトリ>
```

電池で動かす場合は、ZMK と同じように電池の電圧を書きます。

## ライセンス

[Apache License 2.0](LICENSE)。ボード定義の一部は Zephyr の `boards/nordic/nrf5340dk` と `boards/raytac/mdbt53_db_40`（Nordic Semiconductor ASA、Apache-2.0）をもとにしています。
