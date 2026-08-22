# zmk-driver-kscan-4-direction-switch

4方向 + プッシュのスイッチを 5ピン以下で読み取り、ZMK の kscan として扱う外部モジュールです。

- `row = 0`
- `col = 0..4`
  - `0: up`
  - `1: down`
  - `2: left`
  - `3: right`
  - `4: push`

## Example overlay

- P0.20, P0.19, P0.16, P0.18の4ピンで読みとる例(torabo-tsuki LP)

```dts
/ {
    chosen {
        zmk,kscan = &kscan2;
    };

    // Key matrix setting
    // kscan0: kscan0
    
    kscan1: kscan1 {
        compatible = "zmk,kscan-4-direction-switch";

        up-gpios = <&gpio0 19 (GPIO_ACTIVE_LOW | GPIO_PULL_UP)>;
        down-gpios = <&gpio0 18 (GPIO_ACTIVE_LOW | GPIO_PULL_UP)>;
        left-gpios = <&gpio0 19 (GPIO_ACTIVE_LOW | GPIO_PULL_UP)>,
                      <&gpio0 18 (GPIO_ACTIVE_LOW | GPIO_PULL_UP)>;
        right-gpios = <&gpio0 16 (GPIO_ACTIVE_LOW | GPIO_PULL_UP)>;
        push-gpios = <&gpio0 20 (GPIO_ACTIVE_LOW | GPIO_PULL_UP)>;

        wakeup-source;
    };

    kscan2: kscan2 {
        compatible = "zmk,kscan-composite";    
        rows = <6>;
        columns = <7>;

        // 6x7 Matrix
        matrix {
            kscan = <&kscan0>;
        };

        // Add 4-direction switch row. (col0: up, col1: down, col2: left, col3: right, col4:push)
        4-direction {
            kscan = <&kscan1>;
            row-offset = <5>;
        };
    }
};
```

- 別途physical layoutやkeymapの変更が必要です
  - 参考: [torabo-tsuki LP用スニペット](https://github.com/sekigon-gonnoc/zmk-keyboard-torabo-tsuki-lp/tree/master/snippets/kscan-4-direction-switch)