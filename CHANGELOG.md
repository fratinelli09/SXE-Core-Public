# SXE Core - changes

Version numbers: architecture.structure.fix

The strategy interface has its own number (`SXE_API_VERSION` in `file/SDK/StrategyBase.h`):
the engine refuses strategies built for a different one.


## 3.0.1 - 2026-12-08

The markets of the example strategies. Nothing changes in the engine: every golden reference of
3.0.0 is identical.

- `Template.ini` and `SimpleDca.ini` say the markets they are written for, in the line
  `# Markets: futures, spot` under their title: SXE Studio 0.18 shows a strategy only on the
  markets it names (futures when the line is missing), so the examples are now also among its
  spot strategies. The leverage of both is noted as always 1 on spot.
- The Template on the spot market is long only: `direction = short` or `both` stops the run at the
  start ("direction = both is not possible on the spot market (no short): use direction = long, or
  futures") instead of running with every short rejected.
- Tests `template_spot_long` and `template_spot_both` (61 in all).

## 3.0.0 - 2026-12-08

The spot market. Strategy interface 5 (`SXE_API_VERSION`) and C strategy contract 2
(`SXE_STRATEGY_API_VERSION`): strategies are rebuilt. The C interface for programs does not
change (`SXE_C_API_VERSION` 1), but the CMake package is version 3: programs and strategies
built with `find_package(SXE 2.x)` ask for `find_package(SXE 3.0)`. Every golden reference of 2.3.0 is identical to the bit:
futures simulate as before.

- **`[EXCHANGE] market = spot`** simulates the spot market of the symbol: the coins bought with
  the USDT held. `futures` (the default) is the market of the previous versions.
  - A buy costs its USDT in full: the leverage asked by the strategy is filled at 1, and the
    engine says so once in `log.txt` ("Spot market: the strategy asks for leverage 3.00, the
    orders are filled at 1"). Nothing is bought beyond the USDT available, fee included.
  - A sell sells the coins held, at most all of them, and never opens a short: a market sell
    with nothing held and a `LimitSell` are rejected ("spot: nothing to sell", "spot: a sell
    limit would open a short position"). `Close`, `Reduce`, `LimitClose`, `LimitReduce` and
    `StopClose` work as on futures.
  - No funding (`funding_rate` and the funding file are ignored) and no liquidation: a crash
    lowers the value of the coins, it does not take them. Maintenance margin and liquidation
    price are 0.
  - The account: `dAvailable` is the USDT held (minus those reserved by open buy limits),
    `dEquity` the USDT plus the coins at the current price, the position margin what the coins
    cost. Fees are paid in USDT; a refused buy says "insufficient USDT available".
  - `margin_mode = crossed` and `position_mode = hedge` are configuration errors with
    `market = spot`, like an unknown market.
- **The strategy knows the market**: `ExchangeRules::eMarket` (`Market::Futures`,
  `Market::Spot`) in C++, `sxe_rules.market` (`SXE_MARKET_FUTURES`, `SXE_MARKET_SPOT`) in C.
- New tests: golden runs of SimpleDca and of the limit test strategy on spot
  (`golden_spot_simpledca`, `golden_spot_limit`), the leverage warning and the rejected short
  (`spot_leverage`, `spot_no_short`), the configuration errors (`config_spot_crossed`,
  `config_bad_market`), and exchange tests with values calculated by hand (`SpotBuySell`,
  `SpotNoShort`, `SpotNoFundingNoLiquidation`, `SpotAllCash`, `SpotLimitBuy`). 59 tests.

## 2.3.0 - 2026-12-03

Fidelity of the simulation. The strategy interface and the C interface do not change.

- **Liquidated positions count among the closed ones.** `closed cycles` in the summary and
  `cycles` in the C interface and in `sxe.py` now include the liquidations, and `wins` is
  measured on all of them: before, a strategy with 221 gains and 31 liquidations showed 221
  closed cycles out of 221 in profit. Positions closed completely by the offset in cross hedge
  count too. Programs that added `cycles + liquidations` must use `cycles` alone.
- **Gaps in the data.** After missing candles the price path restarts from the first price of the
  new candle: before, the engine walked from the previous close and filled stops at prices that
  were only interpolated.
- **Funding at the times of the history**, also every 4, 2 or 1 hours: before, only the values at
  00:00, 08:00 and 16:00 UTC counted correctly. The fixed `funding_rate` is used at those three
  times where the history has no value. Saved states of the previous versions can be resumed.
- **`funding_multiplier` increases only the funding paid**: before, the funding received was
  multiplied as well, so a stress test could improve the result. Below 1 it reduces both. The
  example configuration now has 1 (real funding) instead of 2.
- **Orders reached by the same price** are filled in the order in which the price meets them, not
  in the order in which they were placed.
- **Dirty data**: rows with the high below the low are skipped and counted; the duration of a
  candle is the most frequent distance between rows, not the one between the first two.

Golden references: in all of them except `golden_bitget` (funding multiplier 2) the cycles are
identical and only the number of closed cycles in the summary changes. New exchange tests for
every point.


## 2.2.1 - 2026-11-27

- Limit orders that open or increase a position are no longer cancelled at the fill for lack
  of available balance. Their margin and fee are locked when the order is placed and become
  position margin at the fill, as on Bitget. Before, in crossed mode the unrealised loss of the
  open position could push the available balance below the order's margin and the engine
  cancelled an order the exchange would have filled (a DCA buy with all the capital committed).
  The loss still counts for the liquidation. The golden references are unchanged; new exchange
  test `LimitFillCrossedFullyCommitted`.


## 2.2.0 - 2026-11-23

The engine of the private edition 2.2, without the parameter tuning: short positions, the C
interface for fills and candles, strategies written in C. Strategy interface 4
(`SXE_API_VERSION`): C++ strategies are rebuilt, and long strategies give the same results.
The C interface only adds functions and fields (`SXE_C_API_VERSION` 1). Every golden reference
of 1.6.0 is identical to the bit, apart from the new `SIDE` column.

### Short positions, one-way and hedge (2.0)

- Short positions (`MarketSell`, `LimitSell`), with PnL, liquidation price, funding (with a
  positive rate the short receives) and slippage on the right side.
- `[EXCHANGE] position_mode`: `one_way` (one direction at a time: an opposite order reduces
  the position and, if larger, reverses it; if the margin is not enough for the new part,
  the whole order is rejected) or `hedge` (long and short together, each with its own
  margin and liquidation).
- Partial closes (`Reduce`, `LimitReduce`: PnL realized on the closed part, margin released
  in proportion), close of one side (`ClosePosition`), stop orders (`StopClose`: stop loss and
  take profit that close at market when the trigger is reached).
- Liquidation as on Bitget: isolated, only the position (it loses its margin); crossed, orders
  cancelled, long and short offset in hedge, then down one tier at a time checking again, and
  only if that is not enough everything is liquidated with the balance at zero. In cross hedge
  the maintenance margin counts the side with the higher value.
- Strategy interface 4: `Position::eSide` and `dRealizedPnL`, `StepContext::longPosition` and
  `shortPosition` (also in `InitContext`), `ExchangeRules::ePositionMode`, `Sell` orders and
  `Stop` order type.
- A cycle goes from the opening of a position until none is left open: `total_result.txt` and
  `result.txt` have the side of the cycle (`long`, `short`, `long+short`), `sxe_cycle.side` in
  the C interface and `Cycle.side` in `sxe.py`. The order log has a `side` column. Cycles can
  also be closed by `stop`.
- `Template` has `direction = long | short | both` (default long, the same as before).

### C interface: fills, candles, candles from memory (2.1)

- `sxe_engine_on_fill`: every fill (open, reduce, close, liquidation, partial liquidation) with
  fee, realized PnL, position and balance after, funding of the position at the close.
- `sxe_engine_on_candle`: at every closed candle OHLC, equity, balance, drawdown, long and
  short positions.
- `sxe_engine_set_candles`: the candles given by the program (copied), without `data_file`
  or `[PATH] data`.
- Inside the engine the candles read from a CSV (`CandleSeries`) can be shared by several
  engines in the same process (`EngineOptions::pCandles`): the multi-run test reads them once.

### Strategies in C (2.2)

- `file/SDK/sxe_strategy.h`: a plain C contract between the engine and a strategy, installed in
  `Target/Include` with the target `SXE::Strategy` in the CMake package (`find_package(SXE 2.2)`).
  A strategy can export C functions (`sxe_strategy_create`, `_init`, `_step`, ...) instead of
  the class `CStrategyBase`: it is built with any compiler (MSVC, MinGW, clang, gcc) without
  linking the engine and can be written in another language. The engine recognises it from
  `sxe_strategy_api_version` and uses it through `CCStrategy`, which translates contexts and
  orders. C++ strategies do not change.

### Tests (53 in total)

- `exchange_positions`: the simulated exchange with values calculated by hand (short, one-way
  reversal, hedge, liquidation prices, cross offset and tier reduction, partial closes, stops,
  state saved and reloaded).
- `golden_short`, `golden_short_crossed`, `golden_short_limit`, `golden_hedge`,
  `golden_hedge_crossed`, `golden_hedge_stop`, `golden_template_both`, `resume_hedge`.
- The test strategy written in C (`TestStrategyC.c`) gives the same cycles as the C++ one in 12
  golden tests (`golden_*_c`); `loader_c_incomplete` checks a C library that lacks exports.
- `api_checks` also checks fills, candles and candles from memory (the same numbers as from
  the CSV, one fill per executed order).


## 1.6.0 - 2026-10-27

The engine, the C interface and the strategy interface do not change (`SXE_C_API_VERSION` 1,
`SXE_API_VERSION` 3). Same results as 1.5.0: the golden references are unchanged.

### Case study

- `docs/case_study.md`: a leveraged DCA bot on BTCUSDT 2023-2024, from the naive backtest
  to the realistic simulation, the drawdown behind the return, leverage, robustness and
  limits, with three charts.
- `docs/case_study.py` runs every simulation of the page with `sxe.py` and redraws the
  charts (pandas and matplotlib), in about 10 seconds.
- New example strategy `SimpleDca` (`file/Strategies/SimpleDca`, `Target/Config/SimpleDca.ini`):
  base order, safety orders every `step_perc` below the first entry, each `size_mult` times
  the previous one, take profit on the average price.

### Fixes

- `EngineConfig.ini`: the comment on `maintenance_tiers` still gave 200 characters as the
  longest line; since 1.3.1 it is 4094.

### Tests (31 in total)

- `golden_simpledca`: the SimpleDca strategy gives exactly the reference result.


## 1.5.0 - 2026-10-27

The C interface and the strategy interface do not change (`SXE_C_API_VERSION` 1,
`SXE_API_VERSION` 3). Same results as 1.4.0: the golden references are unchanged.

### CMake package

- The install adds `Include/sxe.h` and `cmake/SXEConfig.cmake` (+ `SXEConfigVersion.cmake`)
  to `Target` and to the Windows package: another CMake project uses SXE Core with
  `find_package(SXE 1.5 REQUIRED)` and `target_link_libraries(<program> PRIVATE SXE::SXE)`.
- `SXE::SXE` is the C interface only (header and `libSXE.so` / `SXE.dll` + `SXE.lib`); the
  engine libraries it loads stay out of the package. Versions with the same first number are
  compatible.

### Tests (30 in total)

- `cmake_package`: installs SXE Core into a folder, builds a C program outside the project
  with `find_package(SXE)` and runs it.


## 1.4.0 - 2026-10-27

The C interface and the strategy interface do not change (`SXE_C_API_VERSION` 1,
`SXE_API_VERSION` 3). Same results as 1.3.1: the golden references are unchanged.

### SXE Core from Python: sxe.py

- New module `file/Python/sxe.py`, installed next to the library: the C interface from
  Python with `ctypes`, no build step and no dependencies (Python 3.8 or later).
- `sxe.run(config, settings, files=False)` for one run, `sxe.Engine` for callbacks, options
  and `stop()`. Results, cycles and progress as dataclasses with `datetime` in UTC; every
  closed cycle in `Result.cycle_list`, which `pandas.DataFrame()` turns into a table with
  times in UTC (example in the README).
- Errors as exceptions (`ConfigError`, `SetupError`, `RunError`, ...); an exception in a
  callback stops the run and comes out of `run()`; Ctrl+C closes the run and raises
  `KeyboardInterrupt`.
- `run()` releases the GIL: engines in different threads run in parallel.
- The Windows package contains `sxe.py` in `Bin`.

### Tests (29 in total)

- `python_golden_template`, `python_golden_isolated`, `python_golden_limit`: the golden runs
  from Python, identical to the references.
- `python_checks`: callbacks, dataclasses, the pandas table (skipped when pandas is
  missing), runs without files, settings, exceptions, stop from another thread, Ctrl+C,
  4 engines in parallel threads.
- `SxeTest.cmake`: optional `SXE_LAUNCHER`, the program that runs `SXE` (here Python).
- CI: Python 3 and pandas are required on Linux and Windows.


## 1.3.1 - 2026-10-26

Same results as 1.3.0: the golden references are unchanged.

### Fixes

- INI files: lines up to 4094 characters (inih read at most 198, so a configuration with a
  long path, for example a deep folder or a OneDrive folder on Windows, was refused with
  "Invalid line"). A longer line is now reported as "Line N of <file> is too long", also
  through the C interface.
- The Windows package contains the licence of inih (`LICENSE_inih.txt`), required by its
  BSD licence for binary distributions.

### Tests (25 in total)

- `config_long_path`: a configuration with a path of more than 300 characters runs.
- `config_line_too_long`: a line of more than 4094 characters is reported as too long.
- `api_checks`: the same through `sxe_engine_set()`.


## 1.3.0 - 2026-10-26

The strategy interface does not change (`SXE_API_VERSION` 3), but strategies must be
rebuilt on each system. Same results as 1.2.0: the golden references are unchanged and
are the same on Linux and Windows.

### Windows

- Builds with Visual Studio 2022 (MSVC, x64): the engine, `SXE.exe`, the strategies as
  DLLs and the C interface `SXE.dll` + `SXE.lib`.
- CI: a Windows x64 job builds and runs the 23 tests; every release gets
  `SXE-Core-windows-x64.zip`, ready to run.
- `[STRATEGY] library` accepts a name without extension: `Template` becomes
  `libTemplate.so` on Linux and `libTemplate.dll` on Windows.
- `-ffp-contract=off` with GCC/Clang: no fused multiply-add, the same results on every
  processor.
- `.gitattributes`: text files always with LF line ends, also in a Windows checkout.


## 1.2.0 - 2026-10-26

The strategy interface does not change (`SXE_API_VERSION` 3): strategies built for 1.1.0
work without being rebuilt. Same results as 1.1.0: the golden references are unchanged.

### Engine usable from other programs (first step towards the C library)

- Several engines can run in the same process, each in its own thread: `CEngine` takes
  its own `Logger` (until now there was one per process), `run_here()` runs the loop in
  the calling thread and `GetResult()` returns the summary numbers as a `SimResult`.
- `EngineOptions` turns off the cycle archive, the state file and the order log, for runs
  that only need the numbers.
- `CSettings::SetOutputFolders()` moves the output of a run to other folders.
- New tests `multirun_golden_template` and `multirun_golden_isolated` (19 in total).

### C interface: libSXE.so

- New library `libSXE.so` with the C interface `file/Api/Include/sxe.h`: create an engine,
  configure it from `EngineConfig.ini` and/or key by key, run it, read the result. Callbacks
  for log messages, progress and closed cycles; options to turn off the engine files;
  `sxe_engine_stop()` from any thread. Only the `sxe_` functions are exported.
- `CSettings::LoadText()`: configuration from text instead of a file.
- `Logger`: log files can be turned off, messages can be passed to a callback.
- New tests: `api_golden_template`, `api_golden_isolated`, `api_golden_limit` (golden runs
  through the C interface from a C program) and `api_checks` (23 in total).
- Tests: the comparison of resumed runs skipped the cycle open at the end by its old Italian
  description; messages of the test script in English.

## 1.1.0 - 2026-10-23

### Limit orders

- Next to the market orders the strategy can place limit orders through `ctx.orders`:
  `LimitBuy(price, usdt, leverage)` below the market and `LimitClose(price)` of the whole
  position above it, then `Move(id, price)`, `Cancel(id)` and `CancelAll()`. A limit that
  would be filled at once (buy at or above the market, close at or below) is rejected.
- A limit order is filled at its own price, without slippage, with the new maker fee
  (`[EXCHANGE] fee_maker`, default 0.0002 = 0.02%). Market orders keep the taker fee and the
  slippage.
- `[SIMULATION] limit_fill`: `through` (default) = filled when the price goes past the limit
  by `tick_step`, since a limit that is only touched may stay unfilled behind other orders
  at the same price; `touch` = filled as soon as the price reaches it.
- An open buy limit reserves its margin and fee: the available margin goes down. A buy limit
  that no longer has enough margin when it is reached is cancelled. On a liquidation all
  open orders are cancelled; when the position is closed the close limits are cancelled.
- `StepContext`: `vOpenOrders` (open limit orders) and `vFills` (limit orders filled since
  the previous step). `OrderResult`: order type, fee rate and order id.
- Order log: every order with its type (market/limit), id, limit price and fee rate; new
  rows `LIMIT_BUY`, `LIMIT_CLOSE`, `MOVE`, `CANCEL`, `FILL_BUY`, `FILL_CLOSE`. A cycle closed
  by a limit order is marked "limit" in `total_result.txt`. The final summary splits maker
  and taker fees when limit orders were used.
- The simulation state saves the open limit orders: resume works with orders open. States
  saved by 1.0.x are still read.
- Strategy interface 2 -> 3: strategies must be rebuilt. Strategies that use only market
  orders give exactly the same results as before.

### Tests

- `golden_limit`: limit buy and limit close on real data, the close moved with the average
  price.
- `resume_limit`: stop and resume with open limit orders = uninterrupted run.
- `limit_through`, `limit_touch`: hand-made candles checking when a limit is filled, its
  price and its fee.


## 1.0.1 - 2026-10-22

### Fixes

- A strategy could not tell a resumed simulation from a new one.
  A strategy that saves its own state reloaded the state of a previous run even when the
  simulation started from scratch (`resume = 0`). `InitContext` now has `bResume`: true only
  when the engine has restored a saved simulation state, false otherwise.
  Strategy interface 1 -> 2: strategies must be rebuilt.

- With `liquidation = 0` a simulation could give unrealistic results without any notice.
  A position whose equity goes below zero would already have been liquidated on a real
  exchange. The engine now prints a warning the first time this happens in a cycle and the
  final summary reports how many cycles went below zero.

### Tests

- `no_liquidation_warning`: the warning is printed when liquidation is disabled.


## 1.0.0 - 2026-10-22

First public release.
