# SXE Core - Strategy eXecution Engine

A C++17 engine that runs trading strategies as plug-in libraries, with a realistic simulator
of USDT-margined perpetual futures and of the spot market. Run it as a program, or embed it from C++, C, Python or
CMake, on Linux and Windows.

![Equity and drawdown of a leveraged DCA bot, BTCUSDT 2023-2024](docs/case_study/equity.svg)

**Case study: [What a backtest hides](docs/case_study.md).** A leveraged DCA bot closes 380
cycles out of 380 in profit and gains +1003% in two years, yet in August 2024 the account is
66.9% below its peak. On candle closes the same bot gives +805%, without costs +1475%: the
details of the simulation decide the number.

```python
import sys; sys.path.insert(0, "Target/Bin")
import sxe
r = sxe.run("Target/Config/EngineConfig.ini", files=False)
print(f"return {r.return_pct:+.2f}%, max drawdown {r.max_drawdown_pct:.2f}%")
```

Windows package ready to run in every [release](https://github.com/fratinelli09/SXE-Core-Public/releases/latest).
61 tests in CI on Linux arm64 and Windows x64. Version 3.0.1 ([CHANGELOG](CHANGELOG.md)) -
[Italian version](README_IT.md)

The strategy is compiled as a separate shared library (`.so` on Linux, `.dll` on Windows)
and knows nothing about where its prices come from. The engine loads it at runtime, checks
its interface, feeds it market data step by step and executes its orders on a simulated
exchange that reproduces the rules of a real one: long and short positions (one-way or hedge),
market, limit and stop orders, partial closes, taker and maker fees, slippage, isolated/cross
margin, tiered maintenance margin, funding and liquidation. Or the spot market: the coins
bought with the USDT held, with no leverage, no short, no funding and no liquidation.


## Highlights

### Strategies as plug-ins
Write a class, add one macro, build a shared library. The engine refuses libraries that
are not strategies or that were built against a different interface version. Strategies can also be
built outside the project tree with a single CMake function, or written in plain C against
`sxe_strategy.h` and built with any compiler: see [Strategies in C](#strategies-in-c).

### Deterministic, single-threaded engine
One step = data -> funding -> exchange -> `Run()` of the strategy.
Same inputs, same result to the cent: verified by golden tests.

### Realistic futures simulation
Modelled on Bitget BTCUSDT perpetual, all values configurable.

- long and short positions; one-way mode (an opposite order reduces the position and, if
  larger, reverses it) or hedge mode (long and short together, each with its own average
  price, margin and liquidation)
- market orders with taker fee and slippage; limit orders (buy, sell, close, partial close)
  with maker fee and no slippage, filled at their price when the market goes through them by
  one tick (or just touches them), with the margin of open opening orders reserved; stop
  orders (stop loss, take profit on a trigger) that close at market
- partial closes (reduce-only): PnL realized on the closed part, margin released in proportion
- quantity step, minimum quantity, minimum notional
- isolated or cross margin
- progressive tiered maintenance margin (each slice of the position pays its tier's rate)
  and a tier-by-tier liquidation price solver, also for long and short together in cross
- funding at the times of a historical file (every 8, 4, 2 or 1 hours), with a fallback rate
  every 8 hours and a stress multiplier on what is paid: with a positive rate the long pays and
  the short receives
- orders reached by the same price are filled in the order in which the price meets them
- liquidation: isolated loses the position margin and continues; cross first offsets long
  and short (hedge) and steps the position down one tier at a time, and only if that is not
  enough loses the account and stops

### Spot market
`[EXCHANGE] market = spot` simulates the spot market of the same symbol, for strategies that
accumulate the coin (DCA, periodic purchases) without borrowing.

- a buy costs its USDT in full: the leverage asked by the strategy is ignored (the engine warns
  once) and nothing is bought beyond the USDT available, fee included
- a sell sells the coins held, at most all of them: no short (a sell with nothing held or a
  `LimitSell` is rejected with the reason)
- no funding and no liquidation: a crash lowers the value of the coins, it does not take them
- the same orders, fees (fee in USDT), slippage, quantity step and minimum notional as futures
- the equity is the USDT plus the coins at the current price; the strategy reads the market in
  `ExchangeRules::eMarket` (C: `sxe_rules.market`)
- a strategy's settings say the markets it is written for in the line `# Markets: futures, spot`
  under their title (both examples are for both; SXE Studio shows a strategy on the markets it
  names, futures when the line is missing). The Template on spot is long only: `direction =
  short` or `both` stops the run at the start with the reason

### Intra-candle price path
Each candle is walked as a sequence of ticks (close only, by candle direction, low first or
high first) with optional intermediate ticks, so orders and liquidations happen inside the
candle. The strategy only sees closed candles: no look-ahead. If candles are missing in the data
the path restarts from the next candle: no order is filled at prices nobody knows.

### Cycle archive
A cycle goes from the first opening to the moment no position is left open (in one-way,
reversing the position closes a cycle and opens the next one). When it closes, the engine creates
`Backup/b<N>` with a `result.txt` summary, moves there all the log files of the cycle and
appends a row to `total_result.txt`.

### Resume
Stop a simulation with Ctrl+C and resume it later: the result is identical to an
uninterrupted run.

### Configurable data folder and date range
Historical data live in any folder (`[PATH] data`). The period to simulate is set by month
(2023-01 -> 2025-10) or by day, with a warning if the data do not cover it.

### Strict configuration
Every key is validated at startup and all errors are reported at once.

### Embeddable
The same engine is also a shared library with a C interface (`libSXE.so` on Linux,
`SXE.dll` on Windows, `sxe.h`), to use it from other programs and languages: see [Using SXE Core as a library](#using-sxe-core-as-a-library).
From CMake projects with `find_package(SXE)`.
From Python with `import sxe`: see [Using SXE Core from Python](#using-sxe-core-from-python).

### Fast
About 700,000 steps per second on a Raspberry Pi 4: two years of 1-hour candles with
intra-candle ticks run in 0.2 seconds (Template, 439 orders). Every order writes a line in the
order log and every cycle moves files: strategies with many orders are slower, and so is
Windows, where opening a file costs much more (the same run takes a few seconds).

### Tested
59 CTest tests on fixed real market data (BTCUSDT 2023-2024) and on hand-made candles,
run by GitHub Actions on every push on Linux arm64 (GCC 14) and Windows x64 (MSVC), with
the same golden references on both.


## How it works

```
    candles + funding files
              |
              v
       +-------------+       +---------------------------------------+
       |  Data feed  | ----> |  Engine (single thread), every step:  |
       |  ticks in   |       |    1. next tick                       |
       |  the candle |       |    2. funding, when it is due         |
       +-------------+       |    3. exchange: equity, liquidation   |
                             |    4. strategy.Run(ctx)               |
                             |    5. archive closed cycles, state    |
                             +---------------------------------------+
                                  |              |              |
                                  v              v              v
                         +--------------+  +-----------+  +---------------+
                         |  Simulated   |  | Strategy  |  |  Target/Log   |
                         |  exchange    |  | plug-in   |  |  Target/Backup|
                         |  fees, margin|  | libX.so   |  |               |
                         |  tiers, liq. |  |           |  |               |
                         +--------------+  +-----------+  +---------------+
```

The strategy implements five methods, called in this order:

| Method | When | What |
|---|---|---|
| `GetInfo()` | once | name, version, description |
| `LoadConfig(path)` | once | reads its own `.ini` |
| `Init(InitContext)` | once | starting account and position, exchange rules, log and backup folders |
| `Run(StepContext&)` | every step | decides, places orders through `ctx.orders`, returns |
| `Term()` | once | final saves and summary |

`Run()` executes one step and returns: the loop belongs to the engine. The strategy never
reads the clock, never touches the network and never talks to the exchange directly. Time,
prices, account and position arrive in the context; orders go through `ctx.orders`,
synchronously:

| Order | Meaning |
|---|---|
| `MarketBuy(usdt, leverage)` | buy at market: opens or increases the long (one-way: first reduces an open short) |
| `MarketSell(usdt, leverage)` | sell at market: opens or increases the short (spot: sells the coins held) |
| `Close()` | close every open position at market |
| `ClosePosition(side)`, `Reduce(side, qty)` | close the position of one side, or a part of it (reduce-only) |
| `LimitBuy(price, usdt, leverage)` | buy limit below the market (maker fee when filled) |
| `LimitSell(price, usdt, leverage)` | sell limit above the market (opens or increases the short; not on spot) |
| `LimitClose(price)` | close limit of the whole position: above the market for a long, below for a short |
| `LimitReduce(side, price, qty)` | close limit of a part of a position (partial take profit) |
| `StopClose(side, trigger, qty)` | stop loss or take profit: at the trigger it closes at market (qty 0 = all) |
| `Move(id, price)`, `Cancel(id)`, `CancelAll()` | change or remove open orders |

Every result says the order type (market, limit or stop), the fee rate and the order id. The
context has `ctx.position` (one-way: the open position, long or short) and `ctx.longPosition`,
`ctx.shortPosition` (hedge); open orders are in `ctx.vOpenOrders`, the orders filled since the
previous step in `ctx.vFills`. On a liquidation the exchange cancels the orders of the position.


## Quick start

### Windows, ready to run
Every release has `SXE-Core-windows-x64.zip`: extract it and run `Bin\SXE.exe`. It contains
the engine, the example strategy and configuration, the test data and the C interface
(`SXE.dll`, `SXE.lib`, `Include\sxe.h`). It needs the Microsoft Visual C++ Redistributable
(x64), already present on most systems.

### Build on Linux
Requirements: CMake 3.16 or later, a C++17 compiler (tested with GCC 14 on Raspberry Pi OS
64-bit).

```sh
./comp_All.sh test        # build, install into Target/ and run the tests
Target/Bin/SXE            # run the example strategy on the data shipped with the repository
```

`Target/Bin/SXE path/to/other.ini` uses another configuration. A status line shows date,
progress, price and equity. At the end the engine prints a summary (return, max drawdown,
cycles, liquidations, fees, funding, steps per second) and leaves one `Target/Backup/b<N>`
folder per cycle.

Build options:

```sh
./comp_All.sh             # Release build
./comp_All.sh debug       # Debug build
./comp_All.sh test        # Release build + tests
./comp_All.sh clean       # removes the CMake work folder CMakeWork/
```

### Build on Windows
Requirements: Visual Studio 2022 with "Desktop development with C++". From an
"x64 Native Tools Command Prompt", in the project folder:

```bat
cmake -S . -B CMakeWork -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build CMakeWork
ctest --test-dir CMakeWork
cmake --install CMakeWork
Target\Bin\SXE.exe
```


## Example result

The example strategy (Template, moving average crossover 20/50) on the data shipped with
the repository: BTCUSDT 1h, 2023-2024, initial capital 5000 USDT, isolated margin.
`Target/Bin/SXE` prints:

```text
Simulation finished (end of data) at 2025-01-01 00:00: equity 7624.45 USDT (+52.49% on the
initial capital), drawdown max -18.52%, closed cycles 219 (in profit 82), liquidations 0,
orders 439, rejected 0, fees 856.09 USDT, funding 410.29 USDT, last cycle still open
(archived); 136901 steps in ...
```

Equity and drawdown at the close of each cycle, from `Target/Backup/total_result.txt`
(the -18.52% above also counts open positions, tick by tick):

![Equity and drawdown of the Template strategy](docs/equity_template.svg)

The chart is drawn by `python3 docs/equity_chart.py Target/Backup/total_result.txt out.svg`
(standard library only), also for your own runs.

The Template shows how to write a strategy; it is not a strategy to trade.

A second example, `SimpleDca` (a DCA bot with safety orders and take profit), is the
strategy of the [case study](docs/case_study.md): `library = SimpleDca` and
`config = ../Config/SimpleDca.ini` in `EngineConfig.ini`.


## Using your own data

In `Target/Config/EngineConfig.ini`:

```ini
[PATH]
data = /path/to/your/MarketData          ; folder with the historical data

[SIMULATION]
data_file    = BTCUSDT_1h.csv            ; inside the data folder (or an absolute path)
funding_file = BTCUSDT_funding.csv       ; inside the data folder, empty = fixed funding_rate
start_date   = 2023-01
end_date     = 2025-10
```

Relative paths in `EngineConfig.ini` start from `Target/Bin`, so the engine works from any
folder it is launched from.

File formats:

```
candles   date;time(UTC);open;high;low;close;volume
          2023-01-01;00:00;16541.77;16545.7;16508.39;16529.67;4364.8357

funding   timestamp,funding_rate
          2023-01-01 00:00,0.00010000
```


## Writing a strategy

1. Copy `file/Strategies/Template` (a moving-average crossover) to a new folder and rename
   the class and `NAME` in its `CMakeLists.txt`. Copy `Target/Config/Template.ini` as the
   configuration of the new strategy.

2. Implement the methods of `CStrategyBase` (`file/SDK/StrategyBase.h`).

3. Keep the export macro at the end of the `.cpp`:

   ```cpp
   SXE_EXPORT_STRATEGY(CMyStrategy)
   ```

4. Every folder of `file/Strategies` with a `CMakeLists.txt` is built automatically.
   Or build it in a separate project against an installed SXE Core:

   ```cmake
   cmake_minimum_required(VERSION 3.16)
   project(MyStrategies CXX)
   include(<SXE folder>/cmake/SXEStrategy.cmake)
   sxe_add_strategy(NAME My SOURCES CMyStrategy.cpp CONFIG My.ini)
   ```

   This installs `libMy.so` (Windows: `libMy.dll`) into `Target/Bin/Strategies` and `My.ini`
   into `Target/Config`.

5. Select it in `EngineConfig.ini`:

   ```ini
   [STRATEGY]
   library = My
   config  = ../Config/My.ini
   ```

   A name without extension becomes `libMy.so` on Linux and `libMy.dll` on Windows, so the
   same configuration works on both; a full file name is also accepted.

Files the strategy writes in `InitContext::strLogDir` are archived with the cycle
automatically.

A strategy that saves its own state (for example next to its `.ini`) reloads it only when
`InitContext::bResume` is true, that is when the engine resumes a saved simulation. When it
is false the run starts from scratch and any state left by a previous run must be ignored.

### Strategies in C

[`file/SDK/sxe_strategy.h`](file/SDK/sxe_strategy.h) is a plain C contract between the engine
and a strategy: a library that exports `sxe_strategy_api_version`, `sxe_strategy_create`,
`_info`, `_load_config`, `_init`, `_step`, `_term`, `_error` and `_destroy` is loaded like a C++
strategy. It needs only that header (installed in `Target/Include`, `SXE::Strategy` with
`find_package(SXE 3.0)`), does not link the engine and can be built with any compiler (MSVC,
MinGW, clang, gcc) or written in any language that exports C functions. Orders go through the
functions of `sxe_host` during `sxe_strategy_step()`, with the same results as `ctx.orders`.
The test strategy is written in C too (`file/Tests/TestStrategy/TestStrategyC.c`) and gives
the same cycles as the C++ one in every golden test.


## Using SXE Core as a library

Besides the `SXE` program, the build produces `libSXE.so` (Windows: `SXE.dll`): the same
engine behind a C interface, [`file/Api/Include/sxe.h`](file/Api/Include/sxe.h), that any language able to call
C functions can use (C, C++ with any compiler, Python, C#, Rust, ...).

```c
#include <stdio.h>
#include "sxe.h"

static void on_cycle(void* user, const sxe_cycle* c)
{
    (void)user;
    printf("cycle %lld: %+.2f%% (%s)\n", (long long)c->cycle, c->growth_pct, c->closed_by);
}

int main(void)
{
    sxe_engine* e = sxe_engine_create();
    sxe_engine_load_config(e, "Target/Config/EngineConfig.ini");
    sxe_engine_set(e, "SIMULATION", "initial_capital", "10000");
    sxe_engine_set_option(e, SXE_OPT_ARCHIVE, 0);        /* no b<N> folders */
    sxe_engine_on_cycle(e, on_cycle, NULL);

    if(sxe_engine_run(e) != SXE_OK)
        fprintf(stderr, "%s\n", sxe_engine_error(e));
    else
        printf("return %+.2f%%, max drawdown %.2f%%\n",
               sxe_engine_result(e)->return_pct, sxe_engine_result(e)->max_drawdown_pct);

    sxe_engine_destroy(e);
    return 0;
}
```

```sh
gcc -std=c99 main.c -I file/Api/Include -L Target/Bin -lSXE -Wl,-rpath,$PWD/Target/Bin -o main
```

On Windows (x64 Native Tools Command Prompt):

```bat
cl main.c /I file\Api\Include Target\Bin\SXE.lib
set PATH=%CD%\Target\Bin;%PATH%
main.exe
```

Windows finds `SXE.dll` and the engine DLLs it needs only next to the program or in `PATH`:
copy the program into `Target\Bin` or add that folder to `PATH`, as above.

With CMake, the build also installs a package: `Target/Include/sxe.h` and
`Target/cmake/SXEConfig.cmake` (in the Windows package: `Include` and `cmake`). Another CMake
project uses it with:

```cmake
find_package(SXE 3.0 REQUIRED)       # cmake -DCMAKE_PREFIX_PATH=<path>/Target ...
add_executable(main main.c)
target_link_libraries(main PRIVATE SXE::SXE)
```

`SXE::SXE` brings the header and the library. On Linux the program built by CMake finds
`libSXE.so` by itself; on Windows `SXE.dll` must still be next to the program or in `PATH`
(the folder is in the variable `SXE_BIN_DIR`).

- One engine = one run: configure, `sxe_engine_run()`, read the result, destroy. Several
  engines can run at the same time, each in its own thread.
- Configuration: the sections and keys of `EngineConfig.ini`, from a file
  (`sxe_engine_load_config`), one by one (`sxe_engine_set`) or both. Same checks as the
  `SXE` program; every error is returned by `sxe_engine_error()`. Relative paths start from
  the folder of `libSXE.so` / `SXE.dll` (`Target/Bin`), like for `SXE`.
- Callbacks for log messages, progress (every N steps), every closed cycle, every fill
  (`sxe_engine_on_fill`: open, reduce, close, liquidation, partial liquidation) and every
  closed candle (`sxe_engine_on_candle`: equity, balance, drawdown, long and short positions).
- `sxe_engine_set_candles()` gives the candles from memory instead of a CSV file.
- Options to turn off the archive, the state file, the order log and the log files, for
  programs that only need the numbers.
- `sxe_engine_stop()` from another thread (or from a callback) closes the run normally.

The tests run the golden references through the C interface too, from programs written in C
(`file/Tests/Api`).


## Using SXE Core from Python

[`file/Python/sxe.py`](file/Python/sxe.py) runs the engine from Python through the C
interface, with `ctypes`: one file, no build step and no dependencies, Python 3.8 or later.
The build installs it next to the library, in `Target/Bin` (in the Windows package: `Bin`).

```python
import sys
sys.path.insert(0, "Target/Bin")
import sxe

r = sxe.run("Target/Config/EngineConfig.ini",
            settings={"SIMULATION": {"initial_capital": 10000}},
            files=False)            # no archive, state file, order log, log files
print(f"return {r.return_pct:+.2f}%, max drawdown {r.max_drawdown_pct:.2f}%, cycles {r.cycles}")
```

With callbacks and options:

```python
with sxe.Engine() as eng:
    eng.load_config("Target/Config/EngineConfig.ini")
    eng.set("EXCHANGE", "slippage", 0.0001)
    eng.options(archive=False, progress_every=5000)
    eng.on_cycle(lambda c: print(c.cycle, c.closed_by, f"{c.growth_pct:+.2f}%"))
    eng.on_progress(lambda p: print(p.time, p.equity))
    r = eng.run()
```

With pandas (not needed by `sxe.py`), `r.cycle_list` becomes a table with one row per cycle,
as in `total_result.txt`, and times as `datetime64` in UTC:

```python
import pandas as pd

r = sxe.run("Target/Config/EngineConfig.ini", files=False)
df = pd.DataFrame(r.cycle_list)
year = df.groupby(df.open_time.dt.year)
print(pd.DataFrame({
    "cycles": year.size(),
    "return_pct": (year.capital_end.last() / year.capital_start.first() - 1) * 100,
    "worst_drawdown_pct": year.drawdown_pct.min(),
    "fees": year.fees.sum(),
}).round(2))
```

```
           cycles  return_pct  worst_drawdown_pct    fees
open_time
2023          114       29.17               -2.89  408.45
2024          106       11.23               -3.40  423.97
```

`df[df.closed_by == "liquidation"]` gives the liquidations only.

- `Result`, `Cycle` and `Progress` are dataclasses with the fields of `sxe.h`; times are
  `datetime` in UTC.
- Errors are exceptions: `sxe.ConfigError`, `sxe.SetupError`, `sxe.RunError`, ... with the
  text of `sxe_engine_error()`. An exception raised in a callback stops the run and comes out
  of `run()`.
- Ctrl+C during `run()` closes the run like the `SXE` program and then raises
  `KeyboardInterrupt`; `eng.stop()` works from any thread.
- `run()` releases the GIL: several engines in different threads run in parallel.
- The library is the one next to `sxe.py`; `sxe.load(path)` or the environment variable
  `SXE_LIBRARY` choose another one.

The tests run the golden references from Python too (`file/Tests/Python`).


## Configuration

`Target/Config/EngineConfig.ini`, every key is commented in the file:

| Section | Content |
|---|---|
| `[ENGINE]` | mode (SIM), symbol |
| `[STRATEGY]` | strategy library and its configuration file |
| `[PATH]` | Log, Backup and historical data folders |
| `[EXCHANGE]` | market (futures or spot), margin mode, position mode (one-way or hedge), taker and maker fees, slippage, maintenance margin tiers, quantity step, minimum notional |
| `[SIMULATION]` | date range, initial capital, data and funding files, funding fallback and multiplier, intra-candle path, when a limit order is filled, liquidation on/off, resume, state and order log files |
| `[LOG]` | info / warning / error / console output |


## Output

| Path | Content |
|---|---|
| `Target/Log/` | files of the cycle in progress: `log.txt`, `error.txt`, order log (type, price, fee and fee rate of every order), strategy files, simulation state |
| `Target/Backup/b<N>/` | one folder per closed cycle: `result.txt` (open/close, prices, growth, drawdown, max leverage, fees, funding) plus the files moved from Log |
| `Target/Backup/total_result.txt` | one row per cycle, ready for a spreadsheet, with the side of the cycle (long, short, long+short) |


## Tests

`./comp_All.sh test` runs 61 tests on fixed real data (`file/Tests/Data`: BTCUSDT 1h and
funding, 2023-2024) and on a few hand-made candles:

| Test | Checks |
|---|---|
| `loader_not_strategy` | the engine rejects a library that is not a strategy, |
| `loader_old_api` | was built with another interface version, |
| `loader_missing` | or does not exist |
| `config_example` | the example `EngineConfig.ini` is valid |
| `config_long_path`, `config_line_too_long` | a path longer than 200 characters is accepted; a line over the limit (4094 characters) is reported as too long |
| `golden_template` | the Template strategy gives exactly the reference result |
| `golden_simpledca` | the SimpleDca strategy of the case study gives exactly the reference result |
| `golden_isolated` | orders inside the candle, funding, liquidation (isolated margin) |
| `golden_crossed` | the same with cross margin |
| `golden_low_first` | extreme intra-candle path: low first |
| `golden_high_first` | extreme intra-candle path: high first |
| `golden_bitget` | real exchange parameters: tiered maintenance margin, low slippage, funding multiplier |
| `golden_limit` | limit buy and limit close, the close moved when the average price changes |
| `golden_short`, `golden_short_crossed`, `golden_short_limit` | the test strategy on the short side: isolated and cross liquidations, limit sell and limit close |
| `golden_hedge`, `golden_hedge_crossed`, `golden_hedge_stop` | long and short together (hedge): isolated, cross with Bitget tiers and offset, stop loss |
| `golden_template_both` | the Template long and short (`direction = both`): at every cross the position is reversed |
| `golden_*_c` | the same golden runs with the test strategy written in C (`sxe_strategy.h`) |
| `loader_c_incomplete` | the engine rejects a C strategy that does not export every function, saying which |
| `no_liquidation_warning` | with `liquidation = 0` the engine warns when the equity goes below zero: the result is not realistic |
| `resume` | a run stopped mid-candle and resumed gives the same cycles as an uninterrupted one |
| `resume_limit` | the same with open limit orders |
| `resume_hedge` | the same in hedge with limit and stop orders open on both sides |
| `limit_through` | hand-made candles: a limit only touched is not filled, one gone through by a tick is filled at its price with the maker fee |
| `limit_touch` | the same with `limit_fill = touch`: filled as soon as it is touched |
| `golden_spot_simpledca`, `golden_spot_limit` | the SimpleDca strategy and the limit test strategy on the spot market |
| `spot_leverage`, `spot_no_short` | spot: the leverage asked is reported and filled at 1; a sell with nothing held is rejected |
| `template_spot_long`, `template_spot_both` | the Template on spot: long runs, long and short stops at the start with the reason |
| `config_spot_crossed`, `config_bad_market` | spot with cross margin or hedge mode, and an unknown market, are configuration errors |
| `multirun_golden_template` | several engines in one process: a full run, a run that writes no files and 4 runs in parallel give the same numbers |
| `multirun_golden_isolated` | the same with liquidations |
| `exchange_positions` | the simulated exchange with values calculated by hand: spot market (buy and sell, all the USDT, buy limit, no short, funding or liquidation), short, one-way reversal, hedge, liquidation prices, cross offset and tier reduction, partial closes, stops, order of the fills, funding times and multiplier, gaps and dirty rows in the data, state saved and reloaded |
| `api_golden_template`, `api_golden_isolated`, `api_golden_limit` | the same golden runs through the C interface (`libSXE.so` / `SXE.dll`) from a program written in C |
| `api_checks` | C interface: callbacks (also fills and candles), candles from memory, options without files, configuration without files, stop, every error code |
| `python_golden_template`, `python_golden_isolated`, `python_golden_limit` | the same golden runs from Python (`sxe.py`) |
| `python_checks` | `sxe.py`: callbacks, dataclasses, pandas table, `files=False`, exceptions, stop, Ctrl+C, 4 engines in parallel threads |
| `cmake_package` | a program outside SXE Core built with `find_package(SXE)`: install, configure, build, run |
| `benchmark` | steps per second (measurement only) |

Golden tests compare every cycle with the references in `file/Tests/Golden`: any change to
the simulator that alters even one cycle makes them fail. After an intended change the
references are regenerated (and must be reviewed) with:

```sh
SXE_UPDATE_GOLDEN=1 ctest --test-dir CMakeWork -R golden
```


## Project layout

| Folder | Content |
|---|---|
| `file/` | all sources, one folder per component (see [file/README.md](file/README.md)) |
| `file/Api` | C interface: `sxe.h` and `libSXE.so` / `SXE.dll` |
| `file/Python` | `sxe.py`: SXE Core from Python |
| `file/Engine` | the engine loop, strategy loader, cycle archive, state |
| `file/Exchange` | exchange interface and simulated exchange |
| `file/DataFeed` | data feed interface and CSV feed with intra-candle ticks |
| `file/SDK` | the only headers a strategy needs (C++), and `sxe_strategy.h` (C) |
| `file/Settings` | configuration and INI reader |
| `file/Common` | logger, thread, time utilities, shared types |
| `file/Strategies/Template` | example strategy |
| `file/Strategies/SimpleDca` | DCA example, the strategy of the case study |
| `file/Tests` | tests, fixed data, golden references |
| `cmake/` | `sxe_add_strategy`, also for strategies outside the project; `SXEConfig.cmake.in`, the CMake package |
| `docs/` | example chart and `equity_chart.py`, which draws it from `total_result.txt`; the case study (`case_study.md`, `case_study.py`) |
| `Target/Config` | example configuration: `EngineConfig.ini`, `Template.ini`, `SimpleDca.ini` |
| `Target/Bin`, `Include`, `cmake`, `Log`, `Backup` | created by the build and by the runs (not in the repository) |


## Limits of the public edition

- Simulation only: `mode = REAL` is reserved for live trading, not part of this edition.
- One symbol per run.
- Linux and Windows x64; macOS is not tested.


## Public and private edition

This repository is the public edition of SXE Core. The author's private edition is built on top
of this engine: the same simulator, the same strategy interfaces (C++ and C), the same C and
Python interfaces and the same results. Fixes to the simulator are made here and then merged
into the private edition.
The private edition adds the parameter tuning, the periodic deposit (a fixed amount added to the
balance every day, week or month) and the author's own strategies. For information about the private edition see [Contact](#contact).

### Parameter tuning - private edition
SXE_Tune, a separate program: it runs many simulations of the same strategy in parallel
with different parameters and ranks them. Grid, random and zoom search (wide first, then
narrower around the best); rules between parameters written as named formulas, with a summary
to check before the start; constraints, ranking and the best `.ini` ready for SXE. The best
results are then checked on periods not used for the tuning and with the neighbouring
parameter values: the robust choice is the one whose worst case is the highest. The public
engine has what such a program needs: several engines in one process, candles read once and
shared, runs that write no files.

### SXE Studio - in development
SXE Core is being incorporated into SXE Studio, a desktop application for Windows and Linux
that runs entirely on the user's PC. It brings together market charts (several timeframes of
the same asset, on several monitors), candle-by-candle replay of historical data, backtesting
and parameter optimisation, all powered by SXE Core, so that strategies are designed, tested
and tuned in one place and stay private to their author. Historical data are downloaded by
the user from public sources; nothing is hosted by the project. SXE Core remains a separate
engine that runs on its own, as a program or as a library.


## Contact

Francesco Tinelli - [LinkedIn](https://www.linkedin.com/in/francesco-tinelli)

Write to me for questions about SXE Core, for permission to use it commercially
(see [License](#license)) or for information about the private edition.
Bug reports are welcome as GitHub issues.


## License

Copyright (c) 2026 Francesco Tinelli

SXE Core is released under the PolyForm Noncommercial License 1.0.0 (see [LICENSE](LICENSE)):
free to study, use and modify for any noncommercial purpose; commercial use requires the
author's permission.

The INI parser is [inih](https://github.com/benhoyt/inih) by Ben Hoyt, BSD-3-Clause license,
see `file/Settings/LICENSE_inih.txt`.


## Disclaimer

This software is a simulation and research tool. It is not financial advice. Past results,
simulated or real, do not guarantee future results. Trading leveraged derivatives can lose
more than the initial capital.
