# zmk-component-modulo

modulo dev board（Raytac MDBT53-1M／nRF5340）の、Zephyr と [ZMK](https://zmk.dev/) 用のボード定義です。ZMK のモジュールとして、キーボードの zmk-config から使います。

- 対象: modulo dev board Rev 0.3
- 状態: ビルドだけ確認済みです。Rev 0.3 の実機ではまだ確かめていません（基板の到着待ち）。
- ZMK の `main`（Zephyr 4.1、Hardware Model v2）が必要です。ZMK v0.3 以前（Zephyr 3.5）では使えません。

## 中身

```
.
├── boards/
│   ├── biacco42/modulo_dev_board/   # ボード定義
│   └── interconnects/modulo/        # 外周パッド（インターコネクト）の説明（ZMK のメタデータ）
├── dts/bindings/                    # 外周パッドの GPIO ネクサスノードのバインディング
├── scripts/build-uf2.sh             # ZMK と BLE コントローラをビルドして 1 つの UF2 にまとめる
├── tests/                           # 動作確認用のシールド（キーボードには使わない）
└── zephyr/module.yml
```

## ボードターゲット

| ターゲット | 用途 |
|---|---|
| `modulo_dev_board/nrf5340/cpuapp/zmk` | ZMK（app core） |
| `modulo_dev_board/nrf5340/cpuapp` | Zephyr のサンプルなど |
| `modulo_dev_board/nrf5340/cpunet` | net core（BLE コントローラ `hci_ipc`） |

- リビジョンは `0.3.0` だけで、省略するとこれになります（`modulo_dev_board@0.3.0/...` とも書けます）。
- ボード定義に入っているのは、基板に載っているもの（レギュレータ、32.768 kHz 水晶、USB、RGB LED）だけです。キーマトリクスなどはキーボードごとのシールドに書きます。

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

WS2812B（1 個、P0.23）を SPIM4 で駆動するノード `onboard_rgb` があります（エイリアス `led-strip`）。ZMK のアンダーグローとして使う場合は、シールドか設定で次のようにします。

```dts
/ { chosen { zmk,underglow = &onboard_rgb; }; };
```

```
CONFIG_ZMK_RGB_UNDERGLOW=y
```

LED の電源は 3V3 に直結なので、外部電源の制御（`ext-power`）はありません。ボード定義で `CONFIG_ZMK_RGB_UNDERGLOW_EXT_POWER=n` にしてあります。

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
      revision: main
  self:
    path: config
```

## ビルド

modulo dev board には、app core の ZMK と net core の BLE コントローラ（Zephyr の `hci_ipc`）をまとめた 1 つの UF2 を書き込みます。ブートローダだけの基板に ZMK だけの UF2 を書くと、BLE コントローラがないので Bluetooth が動きません。BLE コントローラはビルド済みのものを使わず、ZMK と同じ Zephyr から毎回ビルドします。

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

### Zephyr のサンプル

基板には UART のピンがなく、SWD のパッドもキーボード基板に実装すると隠れるので、コンソールは USB（`cdc-acm-console` スニペット）を使います。

```sh
cd /workspaces/zmk
west build -b modulo_dev_board/nrf5340/cpuapp -S cdc-acm-console zephyr/samples/hello_world -- \
  -DBOARD_ROOT=/workspaces/zmk-modules/zmk-component-modulo
west flash -r uf2   # MODULOBOOT ドライブにコピー（Board-ID で基板を選ぶ）
```

## まだできないこと

- **電池の計測とカットオフ**: ZMK の電池ドライバは分圧回路を ON にしてから 10 ms しか待ちませんが、この基板は約 60 ms 必要です。専用のドライバを用意するまで、電池残量の報告は無効にしてあります（`CONFIG_ZMK_BATTERY_REPORTING=n`）。過放電を防ぐカットオフも未実装なので、乾電池で長時間使わないでください。
- **GitHub Actions でのビルド**: ZMK 標準のワークフローは ZMK だけの UF2 しか作らないので、`hci_ipc` をまとめるワークフローを用意する予定です。今はローカルの dev container でビルドします。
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
