#==========================================================
# SXE Core tests (CTest): ./comp_All.sh test  or  ctest --test-dir CMakeWork
#
# Fixed real data in Data/ (BTCUSDT 1h and funding 2023-2024), expected results in Golden/.
# Test outputs go to CMakeWork/file/Tests/<test>: Target is not touched.
# After an intended change to the simulator the references are regenerated with
#   SXE_UPDATE_GOLDEN=1 ctest --test-dir CMakeWork -R golden
#==========================================================

# test strategy and a library with the interface of another version (not installed)
foreach(TEST_LIB TestStrategy OldApiStrategy)
    add_library(${TEST_LIB} MODULE TestStrategy/C${TEST_LIB}.cpp)
    target_link_libraries(${TEST_LIB} PRIVATE SDK)
    set_target_properties(${TEST_LIB} PROPERTIES
        PREFIX "lib"
        CXX_VISIBILITY_PRESET hidden
        VISIBILITY_INLINES_HIDDEN ON
    )
endforeach()

# the test strategy in C on the C contract (sxe_strategy.h): it links nothing of the engine
add_library(TestStrategyC MODULE TestStrategy/TestStrategyC.c)
target_include_directories(TestStrategyC PRIVATE ${CMAKE_SOURCE_DIR}/file/SDK)
set_target_properties(TestStrategyC PROPERTIES
    PREFIX "lib"
    C_VISIBILITY_PRESET hidden
)

set(SXE_TEST_SOURCE_DIR ${CMAKE_CURRENT_SOURCE_DIR} CACHE INTERNAL "")
set(SXE_TEST_SCRIPT   ${CMAKE_CURRENT_SOURCE_DIR}/SxeTest.cmake CACHE INTERNAL "")
set(SXE_TEST_GOLDEN   ${CMAKE_CURRENT_SOURCE_DIR}/Golden)
set(T_DATA_DIR        ${CMAKE_CURRENT_SOURCE_DIR}/Data CACHE INTERNAL "")
set(TEMPLATE_DIR      ${CMAKE_BINARY_DIR}/file/Strategies/Template)
set(TEMPLATE_CONFIG   ${CMAKE_SOURCE_DIR}/Target/Config/Template.ini)
set(SIMPLEDCA_DIR     ${CMAKE_BINARY_DIR}/file/Strategies/SimpleDca)
set(SIMPLEDCA_CONFIG  ${CMAKE_SOURCE_DIR}/Target/Config/SimpleDca.ini)

#----------------------------------------------------------
# sxe_test_config(<name> LIBRARY .. FOLDER .. STRATEGY_CONFIG .. [DIR ..] [RESUME 0|1]
#                 [INTRABAR n] [MARGIN isolated|crossed] [END_DATE YYYY-MM-DD]
#                 [SLIPPAGE x] [FUNDING_MULT x] [TIERS "limit:rate, ..."] [CAPITAL x] [LIQUIDATION 0|1]
#                 [DATA_FILE file] [LIMIT_FILL through|touch] [POSITION_MODE one_way|hedge]
#                 [MARKET futures|spot])
# defaults = rules the references were created with: slippage 0.02%, funding x1,
# maintenance margin 0.4% on the whole position, capital 5000
# generates CMakeWork/file/Tests/<name>.ini; DIR = Log and Backup folder (default <name>)
#----------------------------------------------------------
function(sxe_test_config NAME)
    cmake_parse_arguments(ARG "" "LIBRARY;FOLDER;STRATEGY_CONFIG;DIR;RESUME;INTRABAR;MARGIN;END_DATE;SLIPPAGE;FUNDING_MULT;TIERS;CAPITAL;LIQUIDATION;DATA_FILE;LIMIT_FILL;POSITION_MODE;MARKET" "" ${ARGN})
    set(T_NAME            ${NAME})
    set(T_LIBRARY         ${ARG_LIBRARY})
    set(T_STRATEGY_FOLDER ${ARG_FOLDER})
    set(T_STRATEGY_CONFIG ${ARG_STRATEGY_CONFIG})
    set(T_DIR             ${CMAKE_CURRENT_BINARY_DIR}/${NAME})
    set(T_RESUME          0)
    set(T_INTRABAR        1)
    set(T_MARGIN          isolated)
    set(T_END_DATE        "${ARG_END_DATE}")
    set(T_SLIPPAGE        0.0002)
    set(T_FUNDING_MULT    1)
    set(T_TIERS           "1000000000000000:0.004")
    set(T_CAPITAL         5000)
    set(T_LIQUIDATION     1)
    set(T_DATA_FILE       BTCUSDT_1h_2023_2024.csv)
    set(T_LIMIT_FILL      through)
    set(T_POSITION_MODE   one_way)
    set(T_MARKET          futures)
    foreach(OPT SLIPPAGE FUNDING_MULT TIERS CAPITAL LIQUIDATION DATA_FILE LIMIT_FILL POSITION_MODE MARKET)
        if(DEFINED ARG_${OPT})
            set(T_${OPT} "${ARG_${OPT}}")
        endif()
    endforeach()
    if(ARG_DIR)
        set(T_DIR ${CMAKE_CURRENT_BINARY_DIR}/${ARG_DIR})
    endif()
    if(DEFINED ARG_RESUME)
        set(T_RESUME ${ARG_RESUME})
    endif()
    if(DEFINED ARG_INTRABAR)
        set(T_INTRABAR ${ARG_INTRABAR})
    endif()
    if(ARG_MARGIN)
        set(T_MARGIN ${ARG_MARGIN})
    endif()
    configure_file(${SXE_TEST_SOURCE_DIR}/EngineConfig.test.ini.in ${CMAKE_CURRENT_BINARY_DIR}/${NAME}.ini @ONLY)
endfunction()

# test strategy configurations: leverage, step at which to stop [, limit_dip: % against the entry
# of a limit increase, with a limit close at +tp%; 0 = market orders only
# [, side: long, short, both [, stop_loss: %, 0 = none]]]
function(sxe_test_strategy_config NAME LEVERAGE STOP_AT_STEP)
    set(T_LEVERAGE     ${LEVERAGE})
    set(T_STOP_AT_STEP ${STOP_AT_STEP})
    set(T_LIMIT_DIP    0)
    set(T_SIDE         long)
    set(T_STOP_LOSS    0)
    if(ARGC GREATER 3)
        set(T_LIMIT_DIP ${ARGV3})
    endif()
    if(ARGC GREATER 4)
        set(T_SIDE ${ARGV4})
    endif()
    if(ARGC GREATER 5)
        set(T_STOP_LOSS ${ARGV5})
    endif()
    configure_file(TestStrategy/TestStrategy.ini.in ${CMAKE_CURRENT_BINARY_DIR}/${NAME}.ini @ONLY)
endfunction()

sxe_test_strategy_config(TestStrategy_lev3  3  0)
sxe_test_strategy_config(TestStrategy_lev10 10 0)
sxe_test_strategy_config(TestStrategy_stop  3  123457)
sxe_test_strategy_config(TestStrategy_limit       3 0      3)
sxe_test_strategy_config(TestStrategy_limit_stop  3 123457 3)
sxe_test_strategy_config(TestStrategy_limit_small 1 0      2)
sxe_test_strategy_config(TestStrategy_short       10 0      0 short)
sxe_test_strategy_config(TestStrategy_short_limit 3  0      3 short)
sxe_test_strategy_config(TestStrategy_both        10 0      0 both)
sxe_test_strategy_config(TestStrategy_both_stop   5  0      0 both 4)
sxe_test_strategy_config(TestStrategy_both_limit  3  0      3 both 6)
sxe_test_strategy_config(TestStrategy_both_limit_stop 3 123457 3 both 6)

set(TEST_DIR ${CMAKE_CURRENT_BINARY_DIR})

# a library that is not a strategy: the engine's own Common library
if(WIN32)
    set(SXE_TEST_NOT_STRATEGY     Common.dll)
    set(SXE_TEST_NOT_STRATEGY_DIR ${CMAKE_RUNTIME_OUTPUT_DIRECTORY})
else()
    set(SXE_TEST_NOT_STRATEGY     libCommon.so)
    set(SXE_TEST_NOT_STRATEGY_DIR ${CMAKE_BINARY_DIR}/file/Common)
endif()

#--- 1. configuration and loading: errors detected ---------------------------
sxe_test_config(loader_not_strategy LIBRARY ${SXE_TEST_NOT_STRATEGY} FOLDER ${SXE_TEST_NOT_STRATEGY_DIR}
                STRATEGY_CONFIG ${TEMPLATE_CONFIG})
add_test(NAME loader_not_strategy COMMAND SXE ${TEST_DIR}/loader_not_strategy.ini)
set_tests_properties(loader_not_strategy PROPERTIES PASS_REGULAR_EXPRESSION "Not an SXE strategy")

sxe_test_config(loader_old_api LIBRARY OldApiStrategy FOLDER ${TEST_DIR}
                STRATEGY_CONFIG ${TEMPLATE_CONFIG})
add_test(NAME loader_old_api COMMAND SXE ${TEST_DIR}/loader_old_api.ini)
set_tests_properties(loader_old_api PROPERTIES PASS_REGULAR_EXPRESSION "interface version")

sxe_test_config(loader_missing LIBRARY libMissing.so FOLDER ${TEST_DIR}
                STRATEGY_CONFIG ${TEMPLATE_CONFIG})
add_test(NAME loader_missing COMMAND SXE ${TEST_DIR}/loader_missing.ini)
set_tests_properties(loader_missing PROPERTIES PASS_REGULAR_EXPRESSION "libMissing.so not found")

# the example EngineConfig.ini must be readable and contain valid values
# (data files and strategy may be missing: only the configuration matters here)
add_test(NAME config_example COMMAND SXE ${CMAKE_SOURCE_DIR}/Target/Config/EngineConfig.ini)
set_tests_properties(config_example PROPERTIES
    PASS_REGULAR_EXPRESSION "SXE START|ERROR|SXE:"
    FAIL_REGULAR_EXPRESSION "Invalid line|too long|is not valid|Required key|out of range|tier '|no tier|invalid date|must be 0 or 1")

# long lines: a path longer than the 200 characters inih reads by default is accepted;
# a line over the limit is reported as too long ("./" is removed when the path is resolved)
string(REPEAT "./" 150 LONG_PATH_PREFIX)
set(T_DATA_DIR "${SXE_TEST_SOURCE_DIR}/${LONG_PATH_PREFIX}Data")
sxe_test_config(config_long_path LIBRARY TestStrategy FOLDER ${TEST_DIR}
                STRATEGY_CONFIG ${TEST_DIR}/TestStrategy_lev3.ini END_DATE 2023-01-31)
add_test(NAME config_long_path COMMAND SXE ${TEST_DIR}/config_long_path.ini)
set_tests_properties(config_long_path PROPERTIES FAIL_REGULAR_EXPRESSION "Invalid line|too long|not found")

string(REPEAT "./" 2100 LONG_PATH_PREFIX)
set(T_DATA_DIR "${SXE_TEST_SOURCE_DIR}/${LONG_PATH_PREFIX}Data")
sxe_test_config(config_line_too_long LIBRARY TestStrategy FOLDER ${TEST_DIR}
                STRATEGY_CONFIG ${TEST_DIR}/TestStrategy_lev3.ini)
add_test(NAME config_line_too_long COMMAND SXE ${TEST_DIR}/config_line_too_long.ini)
set_tests_properties(config_line_too_long PROPERTIES PASS_REGULAR_EXPRESSION "Line 14 of .* is too long: at most 4094 characters")
unset(T_DATA_DIR)

# spot: no margin and no short, so a cross margin or a hedge in the configuration is an error;
# a strategy that asks for leverage is warned once (the orders are filled at 1); a short is refused
sxe_test_config(config_spot_crossed LIBRARY TestStrategy FOLDER ${TEST_DIR}
                STRATEGY_CONFIG ${TEST_DIR}/TestStrategy_lev3.ini MARKET spot MARGIN crossed POSITION_MODE hedge)
add_test(NAME config_spot_crossed COMMAND SXE ${TEST_DIR}/config_spot_crossed.ini)
set_tests_properties(config_spot_crossed PROPERTIES
    PASS_REGULAR_EXPRESSION "margin_mode = crossed is not possible with .EXCHANGE. market = spot.*position_mode = hedge is not possible")
sxe_test_config(config_bad_market LIBRARY TestStrategy FOLDER ${TEST_DIR}
                STRATEGY_CONFIG ${TEST_DIR}/TestStrategy_lev3.ini MARKET options)
add_test(NAME config_bad_market COMMAND SXE ${TEST_DIR}/config_bad_market.ini)
set_tests_properties(config_bad_market PROPERTIES PASS_REGULAR_EXPRESSION "market = 'options' is not valid")
sxe_test_config(spot_leverage LIBRARY TestStrategy FOLDER ${TEST_DIR}
                STRATEGY_CONFIG ${TEST_DIR}/TestStrategy_lev3.ini MARKET spot END_DATE 2023-01-31)
add_test(NAME spot_leverage COMMAND ${CMAKE_COMMAND} -DMODE=LOG_HAS -DSXE=$<TARGET_FILE:SXE>
         -DCONFIG=${TEST_DIR}/spot_leverage.ini -DDIR=${TEST_DIR}/spot_leverage
         "-DPATTERN=Spot market: the strategy asks for leverage 3.00, the orders are filled at 1" -P ${SXE_TEST_SCRIPT})
sxe_test_config(spot_no_short LIBRARY TestStrategy FOLDER ${TEST_DIR}
                STRATEGY_CONFIG ${TEST_DIR}/TestStrategy_short.ini MARKET spot END_DATE 2023-01-31)
add_test(NAME spot_no_short COMMAND ${CMAKE_COMMAND} -DMODE=LOG_HAS -DSXE=$<TARGET_FILE:SXE>
         -DCONFIG=${TEST_DIR}/spot_no_short.ini -DDIR=${TEST_DIR}/spot_no_short
         "-DPATTERN=spot: nothing to sell" -P ${SXE_TEST_SCRIPT})

#--- 2. results identical to the references ---------------------------------
# Template, path following the candle direction
sxe_test_config(golden_template LIBRARY Template FOLDER ${TEMPLATE_DIR} STRATEGY_CONFIG ${TEMPLATE_CONFIG})
# test strategy with leverage 10: orders inside the candle, funding, isolated liquidations
sxe_test_config(golden_isolated LIBRARY TestStrategy FOLDER ${TEST_DIR}
                STRATEGY_CONFIG ${TEST_DIR}/TestStrategy_lev10.ini)
# same strategy in crossed mode: the simulation ends at the first liquidation
sxe_test_config(golden_crossed LIBRARY TestStrategy FOLDER ${TEST_DIR}
                STRATEGY_CONFIG ${TEST_DIR}/TestStrategy_lev10.ini MARGIN crossed)
# extreme paths inside the candle
sxe_test_config(golden_low_first LIBRARY TestStrategy FOLDER ${TEST_DIR}
                STRATEGY_CONFIG ${TEST_DIR}/TestStrategy_lev3.ini INTRABAR 2)
sxe_test_config(golden_high_first LIBRARY TestStrategy FOLDER ${TEST_DIR}
                STRATEGY_CONFIG ${TEST_DIR}/TestStrategy_lev3.ini INTRABAR 3)

# real Bitget rules: tiered maintenance margin, slippage 0.005%, funding x2;
# capital 100,000 with leverage 10: the position exceeds 200,000 USDT, where the tiers matter
sxe_test_config(golden_bitget LIBRARY TestStrategy FOLDER ${TEST_DIR}
                STRATEGY_CONFIG ${TEST_DIR}/TestStrategy_lev10.ini CAPITAL 100000 SLIPPAGE 0.00005 FUNDING_MULT 2
                TIERS "200000:0.004, 1000000:0.005, 5000000:0.007, 15000000:0.01, 50000000:0.02")

# liquidation off: the engine warns that the result is not realistic when the equity goes below zero
sxe_test_config(no_liquidation_warning LIBRARY TestStrategy FOLDER ${TEST_DIR}
                STRATEGY_CONFIG ${TEST_DIR}/TestStrategy_lev10.ini LIQUIDATION 0)
add_test(NAME no_liquidation_warning COMMAND SXE ${TEST_DIR}/no_liquidation_warning.ini)
set_tests_properties(no_liquidation_warning PROPERTIES PASS_REGULAR_EXPRESSION "Equity below zero .* = 0: on a real account")

# limit orders: entry at market, limit buy 3% lower, limit close at +2% moved when the average price changes
sxe_test_config(golden_limit LIBRARY TestStrategy FOLDER ${TEST_DIR}
                STRATEGY_CONFIG ${TEST_DIR}/TestStrategy_limit.ini)

# SimpleDca, the DCA of the case study (docs/case_study.md): safety orders, take profit, leverage 3
sxe_test_config(golden_simpledca LIBRARY SimpleDca FOLDER ${SIMPLEDCA_DIR} STRATEGY_CONFIG ${SIMPLEDCA_CONFIG})

# short: the test strategy on the other side, leverage 10, isolated and crossed liquidations
sxe_test_config(golden_short LIBRARY TestStrategy FOLDER ${TEST_DIR}
                STRATEGY_CONFIG ${TEST_DIR}/TestStrategy_short.ini)
sxe_test_config(golden_short_crossed LIBRARY TestStrategy FOLDER ${TEST_DIR}
                STRATEGY_CONFIG ${TEST_DIR}/TestStrategy_short.ini MARGIN crossed)
# short with limit orders: limit sell above the entry, limit close below
sxe_test_config(golden_short_limit LIBRARY TestStrategy FOLDER ${TEST_DIR}
                STRATEGY_CONFIG ${TEST_DIR}/TestStrategy_short_limit.ini)
# hedge: long and short together, isolated (each with its own liquidation) and crossed (Bitget
# tiers, offset before the liquidation)
sxe_test_config(golden_hedge LIBRARY TestStrategy FOLDER ${TEST_DIR}
                STRATEGY_CONFIG ${TEST_DIR}/TestStrategy_both.ini POSITION_MODE hedge)
sxe_test_config(golden_hedge_crossed LIBRARY TestStrategy FOLDER ${TEST_DIR}
                STRATEGY_CONFIG ${TEST_DIR}/TestStrategy_both.ini POSITION_MODE hedge MARGIN crossed CAPITAL 100000
                TIERS "200000:0.004, 1000000:0.005, 5000000:0.007, 15000000:0.01, 50000000:0.02")
# hedge with a 4% stop loss: closes on a trigger
sxe_test_config(golden_hedge_stop LIBRARY TestStrategy FOLDER ${TEST_DIR}
                STRATEGY_CONFIG ${TEST_DIR}/TestStrategy_both_stop.ini POSITION_MODE hedge)
# Template long and short (direction = both): at every cross the position goes to the other side, leverage 3
file(READ ${TEMPLATE_CONFIG} TEMPLATE_TEXT)
string(REPLACE "direction   = long" "direction   = both" TEMPLATE_TEXT "${TEMPLATE_TEXT}")
string(REPLACE "leverage    = 1" "leverage    = 3" TEMPLATE_TEXT "${TEMPLATE_TEXT}")
file(WRITE ${TEST_DIR}/Template_both.ini "${TEMPLATE_TEXT}")
sxe_test_config(golden_template_both LIBRARY Template FOLDER ${TEMPLATE_DIR} STRATEGY_CONFIG ${TEST_DIR}/Template_both.ini)
# Template on the spot market: long runs, short or both stop at the start with the reason
sxe_test_config(template_spot_both LIBRARY Template FOLDER ${TEMPLATE_DIR} STRATEGY_CONFIG ${TEST_DIR}/Template_both.ini
                MARKET spot END_DATE 2023-01-31)
add_test(NAME template_spot_both COMMAND SXE ${TEST_DIR}/template_spot_both.ini)
set_tests_properties(template_spot_both PROPERTIES
    PASS_REGULAR_EXPRESSION "Strategy Init failed: direction = both is not possible on the spot market")
sxe_test_config(template_spot_long LIBRARY Template FOLDER ${TEMPLATE_DIR} STRATEGY_CONFIG ${TEMPLATE_CONFIG}
                MARKET spot END_DATE 2023-01-31)
add_test(NAME template_spot_long COMMAND ${CMAKE_COMMAND} -DMODE=LOG_HAS -DSXE=$<TARGET_FILE:SXE>
         -DCONFIG=${TEST_DIR}/template_spot_long.ini -DDIR=${TEST_DIR}/template_spot_long
         "-DPATTERN=Template: averages .* long only" -P ${SXE_TEST_SCRIPT})

# spot market: the coins bought with the USDT held. SimpleDca at leverage 1 (safety orders, take
# profit), the test strategy with limit buys and limit closes; no funding, no liquidation
file(READ ${SIMPLEDCA_CONFIG} SIMPLEDCA_TEXT)
string(REGEX REPLACE "leverage *= *[0-9.]+" "leverage = 1" SIMPLEDCA_TEXT "${SIMPLEDCA_TEXT}")
file(WRITE ${TEST_DIR}/SimpleDca_spot.ini "${SIMPLEDCA_TEXT}")
sxe_test_config(golden_spot_simpledca LIBRARY SimpleDca FOLDER ${SIMPLEDCA_DIR} STRATEGY_CONFIG ${TEST_DIR}/SimpleDca_spot.ini
                MARKET spot)
sxe_test_config(golden_spot_limit LIBRARY TestStrategy FOLDER ${TEST_DIR}
                STRATEGY_CONFIG ${TEST_DIR}/TestStrategy_limit_small.ini MARKET spot)

foreach(GOLDEN_TEST golden_template golden_isolated golden_crossed golden_low_first golden_high_first golden_bitget golden_limit
                    golden_simpledca golden_short golden_short_crossed golden_short_limit golden_hedge golden_hedge_crossed
                    golden_hedge_stop golden_template_both golden_spot_simpledca golden_spot_limit)
    add_test(NAME ${GOLDEN_TEST}
             COMMAND ${CMAKE_COMMAND} -DMODE=GOLDEN -DSXE=$<TARGET_FILE:SXE>
                     -DCONFIG=${TEST_DIR}/${GOLDEN_TEST}.ini -DDIR=${TEST_DIR}/${GOLDEN_TEST}
                     -DGOLDEN=${SXE_TEST_GOLDEN}/${GOLDEN_TEST}.txt -P ${SXE_TEST_SCRIPT})
endforeach()

# C contract: the test strategy written in C (TestStrategyC) must give the same cycles as the
# C++ version in every golden test: market, limit and stop orders, reductions, moves,
# cancellations, long, short and hedge. Same configurations, only the library changes.
foreach(GOLDEN_TEST golden_isolated golden_crossed golden_low_first golden_high_first golden_bitget golden_limit
                    golden_short golden_short_crossed golden_short_limit golden_hedge golden_hedge_crossed golden_hedge_stop)
    file(READ ${TEST_DIR}/${GOLDEN_TEST}.ini C_CONFIG_TEXT)
    string(REPLACE "library = TestStrategy" "library = TestStrategyC" C_CONFIG_TEXT "${C_CONFIG_TEXT}")
    string(REPLACE "${TEST_DIR}/${GOLDEN_TEST}/" "${TEST_DIR}/${GOLDEN_TEST}_c/" C_CONFIG_TEXT "${C_CONFIG_TEXT}")
    file(WRITE ${TEST_DIR}/${GOLDEN_TEST}_c.ini "${C_CONFIG_TEXT}")
    add_test(NAME ${GOLDEN_TEST}_c
             COMMAND ${CMAKE_COMMAND} -DMODE=GOLDEN -DSXE=$<TARGET_FILE:SXE>
                     -DCONFIG=${TEST_DIR}/${GOLDEN_TEST}_c.ini -DDIR=${TEST_DIR}/${GOLDEN_TEST}_c
                     -DGOLDEN=${SXE_TEST_GOLDEN}/${GOLDEN_TEST}.txt -P ${SXE_TEST_SCRIPT})
endforeach()

# C contract: library with sxe_strategy_api_version but without the other functions
add_library(IncompleteC MODULE TestStrategy/IncompleteC.c)
target_include_directories(IncompleteC PRIVATE ${CMAKE_SOURCE_DIR}/file/SDK)
set_target_properties(IncompleteC PROPERTIES PREFIX "lib")
sxe_test_config(loader_c_incomplete LIBRARY IncompleteC FOLDER ${TEST_DIR} STRATEGY_CONFIG ${TEMPLATE_CONFIG})
add_test(NAME loader_c_incomplete COMMAND SXE ${TEST_DIR}/loader_c_incomplete.ini)
set_tests_properties(loader_c_incomplete PROPERTIES PASS_REGULAR_EXPRESSION "Incomplete strategy with the C contract.*sxe_strategy_step")

#--- 3. resume: stop mid-candle + resume = uninterrupted run -----------------
sxe_test_config(resume_full LIBRARY TestStrategy FOLDER ${TEST_DIR}
                STRATEGY_CONFIG ${TEST_DIR}/TestStrategy_lev3.ini RESUME 1)
sxe_test_config(resume_stop LIBRARY TestStrategy FOLDER ${TEST_DIR}
                STRATEGY_CONFIG ${TEST_DIR}/TestStrategy_stop.ini DIR resume_split RESUME 1)
sxe_test_config(resume_continue LIBRARY TestStrategy FOLDER ${TEST_DIR}
                STRATEGY_CONFIG ${TEST_DIR}/TestStrategy_lev3.ini DIR resume_split RESUME 1)
add_test(NAME resume
         COMMAND ${CMAKE_COMMAND} -DMODE=RESUME -DSXE=$<TARGET_FILE:SXE>
                 -DCONFIG_FULL=${TEST_DIR}/resume_full.ini -DDIR_FULL=${TEST_DIR}/resume_full
                 -DCONFIG_STOP=${TEST_DIR}/resume_stop.ini -DCONFIG_RESUME=${TEST_DIR}/resume_continue.ini
                 -DDIR_RESUME=${TEST_DIR}/resume_split -P ${SXE_TEST_SCRIPT})

# the same with open limit orders: the state keeps them
sxe_test_config(resume_limit_full LIBRARY TestStrategy FOLDER ${TEST_DIR}
                STRATEGY_CONFIG ${TEST_DIR}/TestStrategy_limit.ini RESUME 1)
sxe_test_config(resume_limit_stop LIBRARY TestStrategy FOLDER ${TEST_DIR}
                STRATEGY_CONFIG ${TEST_DIR}/TestStrategy_limit_stop.ini DIR resume_limit_split RESUME 1)
sxe_test_config(resume_limit_continue LIBRARY TestStrategy FOLDER ${TEST_DIR}
                STRATEGY_CONFIG ${TEST_DIR}/TestStrategy_limit.ini DIR resume_limit_split RESUME 1)
add_test(NAME resume_limit
         COMMAND ${CMAKE_COMMAND} -DMODE=RESUME -DSXE=$<TARGET_FILE:SXE>
                 -DCONFIG_FULL=${TEST_DIR}/resume_limit_full.ini -DDIR_FULL=${TEST_DIR}/resume_limit_full
                 -DCONFIG_STOP=${TEST_DIR}/resume_limit_stop.ini -DCONFIG_RESUME=${TEST_DIR}/resume_limit_continue.ini
                 -DDIR_RESUME=${TEST_DIR}/resume_limit_split -P ${SXE_TEST_SCRIPT})

# hedge with limit and stop orders open on both sides: the state keeps them
sxe_test_config(resume_hedge_full LIBRARY TestStrategy FOLDER ${TEST_DIR}
                STRATEGY_CONFIG ${TEST_DIR}/TestStrategy_both_limit.ini POSITION_MODE hedge RESUME 1)
sxe_test_config(resume_hedge_stop LIBRARY TestStrategy FOLDER ${TEST_DIR}
                STRATEGY_CONFIG ${TEST_DIR}/TestStrategy_both_limit_stop.ini POSITION_MODE hedge DIR resume_hedge_split RESUME 1)
sxe_test_config(resume_hedge_continue LIBRARY TestStrategy FOLDER ${TEST_DIR}
                STRATEGY_CONFIG ${TEST_DIR}/TestStrategy_both_limit.ini POSITION_MODE hedge DIR resume_hedge_split RESUME 1)
add_test(NAME resume_hedge
         COMMAND ${CMAKE_COMMAND} -DMODE=RESUME -DSXE=$<TARGET_FILE:SXE>
                 -DCONFIG_FULL=${TEST_DIR}/resume_hedge_full.ini -DDIR_FULL=${TEST_DIR}/resume_hedge_full
                 -DCONFIG_STOP=${TEST_DIR}/resume_hedge_stop.ini -DCONFIG_RESUME=${TEST_DIR}/resume_hedge_continue.ini
                 -DDIR_RESUME=${TEST_DIR}/resume_hedge_split -P ${SXE_TEST_SCRIPT})

#--- 3b. limit orders on hand-made candles ------------------------------------
# entry at 100 at the first step (no slippage), limit buy at 98, limit close at +2% of the average price.
# 01:00 the low touches 98: filled only with limit_fill = touch; 02:00 the low goes 0.3% below:
# filled with through (tick_step 0.2%); 03:00 the high reaches 104: the close is filled at its price.
# Limit fills at the limit price with the maker fee 0.02%; the cycle is closed by "limit".
foreach(LIMIT_FILL through touch)
    if(LIMIT_FILL STREQUAL "through")
        set(LIMIT_HOUR 02)
        set(LIMIT_ABSENT "^2024-01-01 01:[^|]*\\|FILL_BUY")
    else()
        set(LIMIT_HOUR 01)
        set(LIMIT_ABSENT "^2024-01-01 02:[^|]*\\|FILL_BUY")
    endif()
    sxe_test_config(limit_${LIMIT_FILL} LIBRARY TestStrategy FOLDER ${TEST_DIR}
                    STRATEGY_CONFIG ${TEST_DIR}/TestStrategy_limit_small.ini SLIPPAGE 0
                    DATA_FILE BTCUSDT_limit_test.csv LIMIT_FILL ${LIMIT_FILL})
    add_test(NAME limit_${LIMIT_FILL}
             COMMAND ${CMAKE_COMMAND} -DMODE=ORDERS -DSXE=$<TARGET_FILE:SXE>
                     -DCONFIG=${TEST_DIR}/limit_${LIMIT_FILL}.ini -DDIR=${TEST_DIR}/limit_${LIMIT_FILL}
                     "-DMATCH1=^2024-01-01 01:00[^|]*\\|BUY\\|100.00\\|100.00\\|25.000000\\|1.5000\\|.*\\|market\\|\\|\\|0.000600\\|long$"
                     "-DMATCH2=^2024-01-01 ${LIMIT_HOUR}:[^|]*\\|FILL_BUY\\|[^|]*\\|98.00\\|12.747400\\|0.2498\\|.*\\|limit\\|1\\|98.00\\|0.000200\\|long$"
                     "-DMATCH3=\\|FILL_CLOSE\\|[^|]*\\|101.31\\|37.747400\\|0.7648\\|.*\\|limit\\|2\\|101.31\\|0.000200\\|long$"
                     "-DMATCH4=\\|MOVE\\|"
                     "-DABSENT=${LIMIT_ABSENT}" "-DRESULT_MATCH=^1\\|.*\\|limit\\|long$"
                     -P ${SXE_TEST_SCRIPT})
endforeach()

#--- 4. several engines in one process ---------------------------------------
# full run = light run (no files) = N light runs in parallel, same numbers
add_executable(SxeMultiRunTest MultiRun/SxeMultiRunTest.cpp)
target_link_libraries(SxeMultiRunTest PRIVATE Engine)

foreach(MULTI_TEST golden_template golden_isolated)
    add_test(NAME multirun_${MULTI_TEST}
             COMMAND SxeMultiRunTest ${TEST_DIR}/${MULTI_TEST}.ini ${TEST_DIR}/multirun_${MULTI_TEST} 4)
endforeach()

#--- 5a. simulated exchange: short, one-way and hedge, cross and isolated, stop, tiers -----
add_executable(SxeExchangeTest Exchange/SxeExchangeTest.cpp)
target_link_libraries(SxeExchangeTest PRIVATE Engine)
add_test(NAME exchange_positions COMMAND SxeExchangeTest)

#--- 5b. C interface (libSXE.so / SXE.dll, sxe.h), from programs written in C --------
enable_language(C)
foreach(API_PROGRAM SxeApiRun SxeApiTest)
    add_executable(${API_PROGRAM} Api/${API_PROGRAM}.c)
    target_link_libraries(${API_PROGRAM} PRIVATE SXEApi)
    set_target_properties(${API_PROGRAM} PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
endforeach()

# a run through the C interface gives the same cycles as the SXE program
sxe_test_config(api_golden_template LIBRARY Template FOLDER ${TEMPLATE_DIR} STRATEGY_CONFIG ${TEMPLATE_CONFIG})
sxe_test_config(api_golden_isolated LIBRARY TestStrategy FOLDER ${TEST_DIR}
                STRATEGY_CONFIG ${TEST_DIR}/TestStrategy_lev10.ini)
sxe_test_config(api_golden_limit LIBRARY TestStrategy FOLDER ${TEST_DIR}
                STRATEGY_CONFIG ${TEST_DIR}/TestStrategy_limit.ini)
foreach(API_TEST template isolated limit)
    add_test(NAME api_golden_${API_TEST}
             COMMAND ${CMAKE_COMMAND} -DMODE=GOLDEN -DSXE=$<TARGET_FILE:SxeApiRun>
                     -DCONFIG=${TEST_DIR}/api_golden_${API_TEST}.ini -DDIR=${TEST_DIR}/api_golden_${API_TEST}
                     -DGOLDEN=${SXE_TEST_GOLDEN}/golden_${API_TEST}.txt -P ${SXE_TEST_SCRIPT})
endforeach()

# callbacks, options, configuration without files, errors
sxe_test_config(api_checks LIBRARY TestStrategy FOLDER ${TEST_DIR}
                STRATEGY_CONFIG ${TEST_DIR}/TestStrategy_lev10.ini)
add_test(NAME api_checks
         COMMAND SxeApiTest ${TEST_DIR}/api_checks.ini ${TEST_DIR}/api_checks ${TEST_DIR} TestStrategy
                 ${TEST_DIR}/TestStrategy_lev10.ini ${SXE_TEST_SOURCE_DIR}/Data)

#--- 5b. Python (sxe.py over the C interface) --------------------------------
# skipped without Python 3.8; with the environment variable SXE_REQUIRE_PYTHON (CI) it is required
if(DEFINED ENV{SXE_REQUIRE_PYTHON})
    find_package(Python3 3.8 REQUIRED COMPONENTS Interpreter)
else()
    find_package(Python3 3.8 COMPONENTS Interpreter)
endif()
if(Python3_Interpreter_FOUND)
    set(PYTHON_TESTS_DIR ${SXE_TEST_SOURCE_DIR}/Python)
    # the same golden runs as the C interface, each in its own folder
    sxe_test_config(python_golden_template LIBRARY Template FOLDER ${TEMPLATE_DIR} STRATEGY_CONFIG ${TEMPLATE_CONFIG})
    sxe_test_config(python_golden_isolated LIBRARY TestStrategy FOLDER ${TEST_DIR}
                    STRATEGY_CONFIG ${TEST_DIR}/TestStrategy_lev10.ini)
    sxe_test_config(python_golden_limit LIBRARY TestStrategy FOLDER ${TEST_DIR}
                    STRATEGY_CONFIG ${TEST_DIR}/TestStrategy_limit.ini)
    foreach(API_TEST template isolated limit)
        add_test(NAME python_golden_${API_TEST}
                 COMMAND ${CMAKE_COMMAND} -DMODE=GOLDEN -DSXE_LAUNCHER=${Python3_EXECUTABLE}
                         -DSXE=${PYTHON_TESTS_DIR}/sxe_run.py
                         -DCONFIG=${TEST_DIR}/python_golden_${API_TEST}.ini -DDIR=${TEST_DIR}/python_golden_${API_TEST}
                         -DGOLDEN=${SXE_TEST_GOLDEN}/golden_${API_TEST}.txt -P ${SXE_TEST_SCRIPT})
    endforeach()
    sxe_test_config(python_checks LIBRARY TestStrategy FOLDER ${TEST_DIR}
                    STRATEGY_CONFIG ${TEST_DIR}/TestStrategy_lev10.ini)
    add_test(NAME python_checks
             COMMAND ${Python3_EXECUTABLE} ${PYTHON_TESTS_DIR}/sxe_test.py ${TEST_DIR}/python_checks.ini ${TEST_DIR}/python_checks)
    set_tests_properties(python_golden_template python_golden_isolated python_golden_limit python_checks
                         PROPERTIES ENVIRONMENT "SXE_LIBRARY=$<TARGET_FILE:SXEApi>")
else()
    message(STATUS "Python 3.8 not found: Python tests skipped")
endif()

#--- 5c. CMake package: a program outside SXE Core with find_package(SXE) -------
add_test(NAME cmake_package
         COMMAND ${CMAKE_COMMAND} -DBUILD_DIR=${CMAKE_BINARY_DIR} -DCONFIG=$<CONFIG>
                 -DDIR=${TEST_DIR}/cmake_package -DSOURCE=${SXE_TEST_SOURCE_DIR}/Package
                 "-DGENERATOR=${CMAKE_GENERATOR}" "-DPLATFORM=${CMAKE_GENERATOR_PLATFORM}"
                 -DC_COMPILER=${CMAKE_C_COMPILER} -P ${SXE_TEST_SOURCE_DIR}/Package/PackageTest.cmake)

#--- 6. speed (measurement only) ---------------------------------------------
sxe_test_config(benchmark LIBRARY TestStrategy FOLDER ${TEST_DIR}
                STRATEGY_CONFIG ${TEST_DIR}/TestStrategy_lev3.ini)
add_test(NAME benchmark
         COMMAND ${CMAKE_COMMAND} -DMODE=BENCH -DSXE=$<TARGET_FILE:SXE>
                 -DCONFIG=${TEST_DIR}/benchmark.ini -DDIR=${TEST_DIR}/benchmark -P ${SXE_TEST_SCRIPT})
set_tests_properties(benchmark PROPERTIES LABELS benchmark)
