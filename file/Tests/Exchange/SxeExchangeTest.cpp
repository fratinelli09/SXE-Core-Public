//=============================
// Test of the simulated exchange: short, one-way and hedge, cross and isolated, reductions, stops,
// tiered liquidation, state saving, the spot market. The expected values are calculated by hand
// (formulas in the comments), not taken from the program.
//=============================
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "CCsvFeed.h"
#include "CSimExchange.h"
#include "CSimStateFile.h"

namespace
{
	int nFailed = 0;
	int nChecks = 0;

	void Check(bool b, const std::string& strWhat, int nLine)
	{
		++nChecks;
		if(!b)
		{
			++nFailed;
			std::printf("FAILED (line %d): %s\n", nLine, strWhat.c_str());
		}
	}

	void Near(double dGot, double dWant, const std::string& strWhat, int nLine, double dTol = 1e-6)
	{
		++nChecks;
		if(!(std::fabs(dGot - dWant) <= dTol * std::max(1.0, std::fabs(dWant))))
		{
			++nFailed;
			std::printf("FAILED (line %d): %s = %.10f, expected %.10f\n", nLine, strWhat.c_str(), dGot, dWant);
		}
	}

#define CHECK(b)          Check((b), #b, __LINE__)
#define NEAR(a, b)        Near((a), (b), #a, __LINE__)

	ExchangeRules Rules(MarginMode eMargin, PositionMode eMode, double dSlippage = 0)
	{
		ExchangeRules r;
		r.eMarginMode        = eMargin;
		r.ePositionMode      = eMode;
		r.dFeeTaker          = 0.0006;
		r.dFeeMaker          = 0.0002;
		r.dSlippage          = dSlippage;
		r.dMaintenanceMargin = 0.004;
		r.dQtyStep           = 0.001;
		r.dMinQty            = 0.001;
		r.dMinNotional       = 5;
		return r;
	}

	std::vector<std::pair<double, double>> Tiers()
	{
		return {{200000, 0.004}, {1000000, 0.005}, {5000000, 0.007}};
	}

	int Count(const std::vector<ExchangeEvent>& v, ExchangeEvent::Kind eKind)
	{
		int n = 0;
		for(const ExchangeEvent& e : v)
			n += e.eKind == eKind;
		return n;
	}

	//short opened and closed at market: slippage in favour of the buyer, PnL inverted
	void ShortOpenClose()
	{
		CSimExchange ex(Rules(MarginMode::Isolated, PositionMode::OneWay, 0.0001), 10000);
		ex.Refresh(1000, 100);
		const OrderResult open = ex.MarketSell(1000, 5);			//qty = 1000*5/100 = 50
		CHECK(open.bOk);
		const Position& s = ex.GetPosition(PositionSide::Short);
		CHECK(s.bOpen && s.eSide == PositionSide::Short);
		NEAR(s.dQty, 50);
		NEAR(s.dAvgPrice, 99.99);									//100 * (1 - 0.0001)
		NEAR(s.dMargin, 50 * 99.99 / 5);
		NEAR(ex.GetAccount().dWallet, 10000 - 50 * 99.99 * 0.0006);
		CHECK(ex.GetPosition().eSide == PositionSide::Short);		//one-way: the open position
		CHECK(!ex.GetPosition(PositionSide::Long).bOpen);

		ex.Refresh(2000, 90);
		NEAR(s.dUnrealizedPnL, (99.99 - 90) * 50);
		const OrderResult close = ex.Close();
		CHECK(close.bOk);
		const double dFill = 90 * 1.0001;
		NEAR(close.dFillPrice, dFill);
		NEAR(ex.GetAccount().dWallet, 10000 - 50 * 99.99 * 0.0006 + (99.99 - dFill) * 50 - 50 * dFill * 0.0006);
		CHECK(!ex.AnyOpen());
		CHECK(ex.GetStats().nWins == 1);

		//opening, close (fill) and end of the cycle
		const std::vector<ExchangeEvent> v = ex.TakeEvents();
		CHECK(v.size() == 3 && v[0].eKind == ExchangeEvent::Kind::Open && v[1].eKind == ExchangeEvent::Kind::Close &&
		      v[2].eKind == ExchangeEvent::Kind::Flat);
		if(v.size() == 3)
		{
			NEAR(v[0].dFee, 50 * 99.99 * 0.0006);
			NEAR(v[1].dPnL, (99.99 - dFill) * 50);
			NEAR(v[1].dFee, 50 * dFill * 0.0006);
			CHECK(v[2].strReason == "strategy");
			NEAR(v[2].dCloseFee, 50 * dFill * 0.0006);
			NEAR(v[2].positionBefore.dFeesPaid, 50 * 99.99 * 0.0006);
			CHECK(v[2].positionBefore.eSide == PositionSide::Short);
		}
	}

	//positive funding: the short receives, in isolated the margin grows
	void ShortFunding()
	{
		CSimExchange ex(Rules(MarginMode::Isolated, PositionMode::OneWay), 10000);
		ex.SetSimRules(true, 0.0001, 1);
		ex.ApplyFunding(0, 100);									//first slot: only recorded
		ex.Refresh(10, 100);
		ex.MarketSell(1000, 10);									//100 contracts
		const double dWallet = ex.GetAccount().dWallet;
		const double dMargin = ex.GetPosition(PositionSide::Short).dMargin;
		ex.ApplyFunding(8 * 3600, 100);
		NEAR(ex.GetAccount().dWallet, dWallet + 100 * 100 * 0.0001);
		NEAR(ex.GetPosition(PositionSide::Short).dMargin, dMargin + 1);
		NEAR(ex.GetPosition(PositionSide::Short).dFundingPaid, -1);
		NEAR(ex.CycleFunding(), -1);
	}

	//one-way: a sell larger than the long closes it and opens a short with the rest
	void OneWayFlip()
	{
		CSimExchange ex(Rules(MarginMode::Isolated, PositionMode::OneWay), 10000);
		ex.Refresh(1000, 100);
		ex.MarketBuy(100, 10);										//long 10
		ex.TakeEvents();
		const OrderResult r = ex.MarketSell(150, 10);				//15: closes 10, short 5
		CHECK(r.bOk);
		NEAR(r.dQty, 15);
		CHECK(!ex.GetPosition(PositionSide::Long).bOpen);
		CHECK(ex.GetPosition(PositionSide::Short).bOpen);
		NEAR(ex.GetPosition(PositionSide::Short).dQty, 5);
		NEAR(ex.GetPosition(PositionSide::Short).dMargin, 5 * 100 / 10.0);
		CHECK(ex.GetStats().nClosed == 1);

		const std::vector<ExchangeEvent> v = ex.TakeEvents();
		CHECK(v.size() == 3 && v[0].eKind == ExchangeEvent::Kind::Close && v[1].eKind == ExchangeEvent::Kind::Flat &&
		      v[2].eKind == ExchangeEvent::Kind::Open);
		if(v.size() == 3)
		{
			//the new cycle starts from the balance after the close of the long
			NEAR(v[2].dWalletBefore, v[1].dWalletAfter);
			CHECK(v[2].eSide == PositionSide::Short);
			NEAR(v[2].dPositionQty, 5);
		}

		//a sell smaller than the short increases it; a smaller buy reduces it
		ex.MarketBuy(20, 10);										//2: short from 5 to 3
		NEAR(ex.GetPosition(PositionSide::Short).dQty, 3);
		CHECK(!ex.GetPosition(PositionSide::Long).bOpen);
	}

	//one-way: if the margin is not enough for the new part, the order does nothing
	void OneWayFlipRejected()
	{
		CSimExchange ex(Rules(MarginMode::Isolated, PositionMode::OneWay), 200);
		ex.Refresh(1000, 100);
		ex.MarketBuy(150, 10);										//long 15, margin 150
		ex.TakeEvents();
		const double dWallet = ex.GetAccount().dWallet;
		const OrderResult r = ex.MarketSell(1000, 10);				//100: closes 15, 85 short would be needed
		CHECK(!r.bOk);
		CHECK(ex.GetPosition(PositionSide::Long).bOpen);
		NEAR(ex.GetPosition(PositionSide::Long).dQty, 15);
		NEAR(ex.GetAccount().dWallet, dWallet);
		CHECK(ex.TakeEvents().empty());
		CHECK(ex.GetStats().nClosed == 0);
	}

	//hedge isolated: long and short together; the short liquidated does not touch the long
	void HedgeIsolated()
	{
		CSimExchange ex(Rules(MarginMode::Isolated, PositionMode::Hedge), 10000);
		ex.SetMaintenanceTiers(Tiers());
		ex.Refresh(1000, 100);
		ex.MarketBuy(500, 10);										//long 50
		ex.MarketSell(500, 20);										//short 100, margin 500
		CHECK(ex.GetPosition(PositionSide::Long).bOpen && ex.GetPosition(PositionSide::Short).bOpen);
		CHECK(ex.GetPosition().eSide == PositionSide::Long);		//hedge: GetPosition() is the long

		//liquidation price of the short: margin + qty*(avg - P) = 0.004*qty*P + 0.0006*qty*P
		const Position& s = ex.GetPosition(PositionSide::Short);
		const double dLiq = (s.dMargin + s.dQty * s.dAvgPrice) / (s.dQty * (1 + 0.004 + 0.0006));
		NEAR(s.dLiquidationPrice, dLiq);
		ex.TakeEvents();

		const double dWallet = ex.GetAccount().dWallet;
		ex.Refresh(2000, dLiq * 0.9999);
		CHECK(ex.GetPosition(PositionSide::Short).bOpen);
		ex.Refresh(3000, dLiq * 1.0001);
		CHECK(!ex.GetPosition(PositionSide::Short).bOpen);
		CHECK(ex.GetPosition(PositionSide::Long).bOpen);
		NEAR(ex.GetAccount().dWallet, dWallet - 500);
		CHECK(ex.TakeLiquidated());
		const std::vector<ExchangeEvent> v = ex.TakeEvents();
		CHECK(Count(v, ExchangeEvent::Kind::Liquidation) == 1 && Count(v, ExchangeEvent::Kind::Flat) == 0);
	}

	//liquidation price of long and short, isolated and cross: nothing just before, liquidated just after
	void LiquidationPrices()
	{
		for(MarginMode eMargin : {MarginMode::Isolated, MarginMode::Crossed})
			for(PositionSide eSide : {PositionSide::Long, PositionSide::Short})
			{
				CSimExchange ex(Rules(eMargin, PositionMode::OneWay), 1000);
				ex.SetMaintenanceTiers(Tiers());
				ex.Refresh(1000, 100);
				if(eSide == PositionSide::Long)
					ex.MarketBuy(500, 20);
				else
					ex.MarketSell(500, 20);
				const double dLiq = ex.GetPosition().dLiquidationPrice;
				CHECK(dLiq > 0);
				const double dSafe = eSide == PositionSide::Long ? dLiq * 1.0001 : dLiq * 0.9999;
				const double dGone = eSide == PositionSide::Long ? dLiq * 0.9999 : dLiq * 1.0001;
				ex.Refresh(2000, dSafe);
				CHECK(ex.AnyOpen());
				ex.Refresh(3000, dGone);
				CHECK(!ex.AnyOpen());
				//isolated: the margin is lost; cross: everything is lost
				if(eMargin == MarginMode::Crossed)
					NEAR(ex.GetAccount().dWallet, 0);
				else
					NEAR(ex.GetAccount().dWallet, 1000 - 500 * 20 * 0.0006 - 500);
				const std::vector<ExchangeEvent> v = ex.TakeEvents();
				CHECK(Count(v, ExchangeEvent::Kind::Flat) == 1);
				CHECK(!v.empty() && v.back().strReason == "liquidation");
			}
	}

	//hedge cross: long and short offset each other before the liquidation
	void HedgeCrossNetting()
	{
		CSimExchange ex(Rules(MarginMode::Crossed, PositionMode::Hedge), 1000);
		ex.SetMaintenanceTiers(Tiers());
		ex.Refresh(1000, 100);
		ex.MarketBuy(500, 20);										//long 100
		ex.MarketSell(300, 20);										//short 60
		NEAR(ex.GetAccount().dWallet, 1000 - 6 - 3.6);
		//balance + 100*(P-100) + 60*(100-P) = 0.004*100*P + 0.0006*100*P  ->  P = 3009.6 / 39.54
		NEAR(ex.GetPosition(PositionSide::Long).dLiquidationPrice, 3009.6 / 39.54);
		NEAR(ex.GetPosition(PositionSide::Short).dLiquidationPrice, 3009.6 / 39.54);
		ex.TakeEvents();

		ex.Refresh(2000, 76);
		//60 per side closed at 76 with the taker fee: a long of 40 is left, healthy
		CHECK(!ex.GetPosition(PositionSide::Short).bOpen);
		CHECK(ex.GetPosition(PositionSide::Long).bOpen);
		NEAR(ex.GetPosition(PositionSide::Long).dQty, 40);
		NEAR(ex.GetAccount().dWallet, 1000 - 6 - 3.6 - 60 * 76 * 0.0006 * 2);
		CHECK(ex.GetStats().nPartialLiquidations == 2);
		CHECK(ex.GetStats().nLiquidations == 0);
		CHECK(ex.TakeLiquidated() == false);
		CHECK(Count(ex.TakeEvents(), ExchangeEvent::Kind::PartialLiquidation) == 2);
	}

	//cross beyond the first tier: it steps down one tier instead of liquidating everything
	void CrossTierReduction()
	{
		CSimExchange ex(Rules(MarginMode::Crossed, PositionMode::OneWay), 30000);
		ex.SetMaintenanceTiers(Tiers());
		ex.Refresh(1000, 100);
		ex.MarketBuy(20000, 20);									//4000 contracts, 400,000 USDT
		NEAR(ex.GetPosition().dQty, 4000);
		ex.TakeEvents();

		ex.Refresh(2000, 93);
		//372,000 USDT in the second tier: reduced to 200,000 / 93 = 2150.537 (step 0.001 rounded up)
		const double dReduce = std::ceil((4000 - 200000.0 / 93) / 0.001 - 1e-9) * 0.001;
		CHECK(ex.AnyOpen());
		NEAR(ex.GetPosition().dQty, 4000 - dReduce);
		NEAR(ex.GetAccount().dWallet, 30000 - 240 + (93 - 100) * dReduce - dReduce * 93 * 0.0006);
		CHECK(ex.GetStats().nPartialLiquidations == 1 && ex.GetStats().nLiquidations == 0);
	}

	//reduction of a part: PnL realized, margin released in proportion, average unchanged
	void PartialReduce()
	{
		CSimExchange ex(Rules(MarginMode::Isolated, PositionMode::OneWay), 10000);
		ex.Refresh(1000, 100);
		ex.MarketBuy(100, 10);
		ex.Refresh(2000, 110);
		const double dWallet = ex.GetAccount().dWallet;
		const OrderResult r = ex.Reduce(PositionSide::Long, 4);
		CHECK(r.bOk);
		const Position& p = ex.GetPosition();
		NEAR(p.dQty, 6);
		NEAR(p.dAvgPrice, 100);
		NEAR(p.dMargin, 60);
		NEAR(p.dRealizedPnL, 40);
		NEAR(ex.GetAccount().dWallet, dWallet + 40 - 4 * 110 * 0.0006);
		CHECK(ex.Reduce(PositionSide::Short, 1).bOk == false);		//no short
		CHECK(ex.Reduce(PositionSide::Long, 100).bOk);				//more than the position: closes it
		CHECK(!ex.AnyOpen());
	}

	//stop loss: triggers when the price falls to the trigger, closes at market
	void StopLoss()
	{
		CSimExchange ex(Rules(MarginMode::Isolated, PositionMode::OneWay), 10000);
		ex.Refresh(1000, 100);
		ex.MarketBuy(100, 10);
		CHECK(!ex.StopClose(PositionSide::Long, 100, 0).bOk);		//trigger at the price: rejected
		const OrderResult stop = ex.StopClose(PositionSide::Long, 95, 0);
		CHECK(stop.bOk && stop.eType == OrderType::Stop);
		const OrderResult tp = ex.StopClose(PositionSide::Long, 110, 4);	//partial take profit above
		CHECK(tp.bOk);
		ex.TakeEvents();

		ex.Refresh(2000, 96);
		CHECK(ex.AnyOpen() && ex.GetOpenOrders().size() == 2);
		ex.Refresh(3000, 111);
		NEAR(ex.GetPosition().dQty, 6);
		ex.Refresh(4000, 94.9);
		CHECK(!ex.AnyOpen());
		CHECK(ex.GetOpenOrders().empty());
		const std::vector<Fill> vFills = ex.TakeFills();
		CHECK(vFills.size() == 2 && vFills.back().eType == OrderType::Stop);
		const std::vector<ExchangeEvent> v = ex.TakeEvents();
		CHECK(!v.empty() && v.back().eKind == ExchangeEvent::Kind::Flat && v.back().strReason == "stop");
	}

	//limits: a sell above the market opens the short, a close below the market closes it
	void LimitShort()
	{
		CSimExchange ex(Rules(MarginMode::Isolated, PositionMode::OneWay), 10000);
		ex.SetLimitRules(false, 0);
		ex.Refresh(1000, 100);
		CHECK(!ex.LimitSell(99, 100, 10).bOk);						//below the market: rejected
		const OrderResult r = ex.LimitSell(105, 100, 10);
		CHECK(r.bOk);
		NEAR(r.dQty, 9.523);										//100*10/105 = 9.5238 at step 0.001
		ex.Refresh(2000, 104);
		CHECK(!ex.AnyOpen());
		ex.Refresh(3000, 105.5);
		CHECK(ex.GetPosition(PositionSide::Short).bOpen);
		NEAR(ex.GetPosition().dAvgPrice, 105);
		CHECK(!ex.LimitClose(106).bOk);								//close of a short above the market
		CHECK(ex.LimitClose(95).bOk);
		CHECK(ex.LimitReduce(PositionSide::Short, 98, 2).bOk);
		ex.Refresh(4000, 97);
		NEAR(ex.GetPosition().dQty, 9.523 - 2);
		ex.Refresh(5000, 94);
		CHECK(!ex.AnyOpen());
		const std::vector<ExchangeEvent> v = ex.TakeEvents();
		CHECK(!v.empty() && v.back().strReason == "limit");
		NEAR(ex.GetAccount().dWallet, 10000 - 9.523 * 105 * 0.0002 + (105 - 98) * 2 - 2 * 98 * 0.0002
		                                + (105 - 95) * 7.523 - 7.523 * 95 * 0.0002);
	}

	//crossed with all the capital committed (position + limit buy): when the price reaches the
	//limit the unrealised loss has pushed the available balance below the order's margin, but
	//that margin was already locked and the order fills (as on Bitget)
	void LimitFillCrossedFullyCommitted()
	{
		CSimExchange ex(Rules(MarginMode::Crossed, PositionMode::OneWay), 10000);
		ex.SetLimitRules(false, 0);
		ex.Refresh(1000, 100);
		CHECK(ex.MarketBuy(4500, 3).bOk);							//qty = 4500*3/100 = 135
		const double dWallet = 10000 - 135 * 100 * 0.0006;			//9991.9
		//available = 9991.9 - 135*100/3 = 5491.9; reserved 170.526*95/3 + 170.526*95*0.0002 = 5403.2
		const OrderResult r = ex.LimitBuy(95, 5400, 3);				//qty = 5400*3/95 = 170.5263 to the step
		CHECK(r.bOk);
		NEAR(r.dQty, 170.526);

		//at 95: loss 135*5 = 675, available without the order 9991.9 - 675 - 135*95/3 = 5041.9 < 5403.2
		ex.Refresh(2000, 95);
		CHECK(ex.GetOpenOrders().empty());
		const Position& p = ex.GetPosition(PositionSide::Long);
		NEAR(p.dQty, 135 + 170.526);
		NEAR(p.dAvgPrice, (135 * 100 + 170.526 * 95) / (135 + 170.526));
		NEAR(p.dMargin, 4500 + 170.526 * 95 / 3);
		NEAR(ex.GetAccount().dWallet, dWallet - 170.526 * 95 * 0.0002);
	}

	//hedge: a sell with the long open opens the short, it does not reduce the long
	void HedgeKeepsBoth()
	{
		CSimExchange ex(Rules(MarginMode::Crossed, PositionMode::Hedge), 10000);
		ex.Refresh(1000, 100);
		ex.MarketBuy(100, 10);
		ex.MarketSell(50, 10);
		NEAR(ex.GetPosition(PositionSide::Long).dQty, 10);
		NEAR(ex.GetPosition(PositionSide::Short).dQty, 5);
		ex.ClosePosition(PositionSide::Long);
		CHECK(ex.AnyOpen());
		const std::vector<ExchangeEvent> v = ex.TakeEvents();
		CHECK(Count(v, ExchangeEvent::Kind::Flat) == 0);
		ex.Close();
		CHECK(!ex.AnyOpen());
		CHECK(Count(ex.TakeEvents(), ExchangeEvent::Kind::Flat) == 1);
	}

	//text file in the temporary folder, removed at the end
	struct TempFile
	{
		std::string strPath;
		TempFile(const char* pszName, const std::string& strText):
			strPath((std::filesystem::temp_directory_path() / pszName).string())
		{
			std::ofstream(strPath) << strText;
		}
		~TempFile() { std::error_code ec; std::filesystem::remove(strPath, ec); }
	};

	//one gain and one liquidation: two closed positions, one in profit
	void LiquidationIsClosed()
	{
		for(MarginMode eMargin : {MarginMode::Isolated, MarginMode::Crossed})
		{
			CSimExchange ex(Rules(eMargin, PositionMode::OneWay), 1000);
			ex.Refresh(1000, 100);
			ex.MarketBuy(500, 10);
			ex.Refresh(2000, 110);
			ex.Close();
			ex.MarketBuy(500, 20);
			ex.Refresh(3000, 80);
			CHECK(!ex.AnyOpen());
			CHECK(ex.GetStats().nClosed == 2);
			CHECK(ex.GetStats().nWins == 1);
			CHECK(ex.GetStats().nLiquidations == 1);
		}

		//a part closed with a large gain covers the margin lost: in profit
		CSimExchange ex(Rules(MarginMode::Isolated, PositionMode::OneWay), 1000);
		ex.Refresh(1000, 100);
		ex.MarketBuy(100, 10);										//long 10, margin 100
		ex.Refresh(2000, 150);
		ex.Reduce(PositionSide::Long, 8);							//+400, margin left 20
		ex.Refresh(3000, 80);
		CHECK(!ex.AnyOpen());
		CHECK(ex.GetStats().nClosed == 1 && ex.GetStats().nWins == 1 && ex.GetStats().nLiquidations == 1);
	}

	//settlements at the times of the history (every 4 hours), fixed rate at the 8-hour times without a value
	void FundingTimes()
	{
		const long long nDay = 1704067200;							//2024-01-01 00:00 UTC
		const TempFile file("sxe_exchange_test_funding.csv",
		                    "timestamp,funding_rate\n2024-01-01 04:00,0.001\n2024-01-01 08:00,0.002\n"
		                    "2024-01-01 12:00,-0.0005\n2024-01-01 12:00,-0.0005\n");
		CSimExchange ex(Rules(MarginMode::Crossed, PositionMode::OneWay), 10000);
		std::string strError;
		ex.SetSimRules(true, 0.0001, 1);
		CHECK(ex.LoadFunding(file.strPath, strError));
		CHECK(ex.FundingCount() == 3);								//the repeated row counts once
		ex.ApplyFunding(nDay + 3600, 100);
		ex.Refresh(nDay + 3600, 100);
		ex.MarketBuy(1000, 1);										//10 contracts, 1000 USDT
		const double vPaid[] = {0, 0, 1, 1, 1, 1, 3, 3, 3, 3, 2.5, 2.5, 2.5, 2.5, 2.6};
		for(int h = 2; h <= 16; h++)
		{
			ex.ApplyFunding(nDay + h * 3600, 100);
			NEAR(ex.GetStats().dFundingPaid, vPaid[h - 2]);
		}

		//the same period in one candle: the same total
		CSimExchange gap(Rules(MarginMode::Crossed, PositionMode::OneWay), 10000);
		gap.SetSimRules(true, 0.0001, 1);
		gap.LoadFunding(file.strPath, strError);
		gap.ApplyFunding(nDay + 3600, 100);
		gap.Refresh(nDay + 3600, 100);
		gap.MarketBuy(1000, 1);
		gap.ApplyFunding(nDay + 16 * 3600, 100);
		NEAR(gap.GetStats().dFundingPaid, 2.6);
	}

	//the multiplier increases what is paid, never what is received; 0 = no funding at all
	void FundingMultiplier()
	{
		const double vMultiplier[] = {1, 2, 0.5, 0};
		const double vLong[]       = {1, 2, 0.5, 0};				//1000 USDT * 0.001 paid
		const double vShort[]      = {-1, -1, -0.5, 0};				//received
		for(int i = 0; i < 4; i++)
			for(PositionSide eSide : {PositionSide::Long, PositionSide::Short})
			{
				CSimExchange ex(Rules(MarginMode::Crossed, PositionMode::OneWay), 10000);
				ex.SetSimRules(true, 0.001, vMultiplier[i]);
				ex.ApplyFunding(0, 100);
				ex.Refresh(10, 100);
				if(eSide == PositionSide::Long)
					ex.MarketBuy(1000, 1);
				else
					ex.MarketSell(1000, 1);
				ex.ApplyFunding(8 * 3600, 100);
				NEAR(ex.GetStats().dFundingPaid, eSide == PositionSide::Long ? vLong[i] : vShort[i]);
			}
	}

	//a buy at 95 and a stop at 90 both reached by the same price: first the buy, then the stop of
	//the whole position, whatever the order in which they were placed
	void FillsInPriceOrder()
	{
		double vWallet[2] = {0, 0};
		for(int k = 0; k < 2; k++)
		{
			CSimExchange ex(Rules(MarginMode::Crossed, PositionMode::OneWay), 10000);
			ex.Refresh(1000, 100);
			ex.MarketBuy(1000, 1);
			if(k == 0)
				ex.StopClose(PositionSide::Long, 90, 0);
			ex.LimitBuy(95, 950, 1);
			if(k == 1)
				ex.StopClose(PositionSide::Long, 90, 0);
			ex.Refresh(2000, 85);
			CHECK(!ex.AnyOpen());
			const std::vector<Fill> v = ex.TakeFills();
			CHECK(v.size() == 2 && v[0].eType == OrderType::Limit && v[1].eType == OrderType::Stop);
			vWallet[k] = ex.GetAccount().dWallet;
		}
		//10 at 100 and 10 at 95, closed at 85
		NEAR(vWallet[0], 10000 - 1000 * 0.0006 - 950 * 0.0002 - 150 - 100 - 1700 * 0.0006);
		NEAR(vWallet[1], vWallet[0]);
	}

	//gap in the data: no price invented inside it, a stop fills at the first price after the gap
	void FeedGap()
	{
		const TempFile file("sxe_exchange_test_gap.csv",
		                    "t,o,h,l,c,v\n2024-01-01 00:00,100,100,100,100,1\n2024-01-01 01:00,100,100,100,100,1\n"
		                    "2024-01-03 00:00,70,71,69,70,1\n2024-01-03 01:00,72,72,72,72,1\n");
		CCsvFeed feed;
		CHECK(feed.Load(file.strPath, "", ""));
		CHECK(feed.Gaps() == 1);
		feed.SetTicks(2, 0.002);
		CSimExchange ex(Rules(MarginMode::Crossed, PositionMode::OneWay), 10000);
		MarketStep step;
		bool bStarted = false;
		std::vector<Fill> vFills;
		double dFirstAfterGap = 0, dSecondAfter = 0;
		while(feed.Next(step))
		{
			if(step.bFirstTick && step.nCandleTime == 1704240000)
				dFirstAfterGap = step.dPrice;
			if(step.bFirstTick && step.nCandleTime == 1704243600)
				dSecondAfter = step.dPrice;
			ex.Refresh(step.nTime, step.dPrice);
			for(const Fill& f : ex.TakeFills())
				vFills.push_back(f);
			if(!bStarted)
			{
				bStarted = true;
				ex.MarketBuy(1000, 1);
				ex.StopClose(PositionSide::Long, 95, 0);
			}
		}
		NEAR(dFirstAfterGap, 70);									//the open of the candle after the gap
		CHECK(dSecondAfter > 70 && dSecondAfter < 70.5);			//no gap: intermediate ticks from the close
		CHECK(vFills.size() == 1);
		if(vFills.size() == 1)
			NEAR(vFills[0].dPrice, 70);
	}

	//interval from the most frequent distance, rows with the high below the low discarded
	void FeedDirtyData()
	{
		const TempFile file("sxe_exchange_test_dirty.csv",
		                    "t,o,h,l,c,v\n2024-01-01 00:00,100,101,99,100,1\n2024-01-01 05:00,100,101,99,100,1\n"
		                    "2024-01-01 06:00,100,101,99,100,1\n2024-01-01 07:00,100,90,120,100,1\n"
		                    "2024-01-01 08:00,100,101,99,100,1\n2024-01-01 09:00,100,101,99,100,1\n"
		                    "2024-01-01 09:30,100,101,99,100,1\n");
		CCsvFeed feed;
		CHECK(feed.Load(file.strPath, "", ""));
		CHECK(feed.Count() == 6);
		CHECK(feed.SkippedRows() == 1);
		CHECK(feed.Interval() == 3600);
		CHECK(feed.Gaps() == 2);									//00:00-05:00 and the row discarded
		feed.SetTicks(1, 0.002);
		MarketStep step;
		long long nLast = 0;
		bool bForward = true;
		while(feed.Next(step))
		{
			bForward = bForward && step.nTime >= nLast;
			nLast = step.nTime;
		}
		CHECK(bForward);
	}

	//state of a version before 2.3: the funding is saved as the number of the 8-hour slot
	void OldStateFunding()
	{
		CSimExchange ex(Rules(MarginMode::Crossed, PositionMode::OneWay), 10000);
		ex.ApplyFunding(10 * 8 * 3600 + 7200, 100);
		SimState state;
		state.strDataFile = "x.csv";
		state.strStrategy = "test";
		state.exchange    = ex.GetSnapshot();
		const TempFile file("sxe_exchange_test_old_state.txt", "");
		std::string strError;
		CHECK(CSimStateFile::Save(file.strPath, state, strError));
		SimState loaded;
		CHECK(CSimStateFile::Load(file.strPath, loaded, strError));
		CHECK(loaded.exchange.nFundingTime == 10 * 8 * 3600 + 7200);

		std::string strText, strLine;
		{
			std::ifstream in(file.strPath);
			while(std::getline(in, strLine))
				strText += (strLine.rfind("funding_time", 0) == 0 ? std::string("funding_slot = 10") : strLine) + "\n";
		}
		std::ofstream(file.strPath) << strText;
		SimState old;
		CHECK(CSimStateFile::Load(file.strPath, old, strError));
		CHECK(old.exchange.nFundingTime == 10 * 8 * 3600);
	}

	//state saved and reloaded: positions, orders (stops too) and totals of the cycle
	void StateRoundTrip()
	{
		CSimExchange ex(Rules(MarginMode::Isolated, PositionMode::Hedge), 10000);
		ex.Refresh(1000, 100);
		ex.MarketBuy(100, 10);
		ex.MarketSell(200, 5);
		ex.Reduce(PositionSide::Short, 3);
		ex.StopClose(PositionSide::Short, 120, 0);
		ex.LimitBuy(90, 100, 10);

		SimState state;
		state.strDataFile = "x.csv";
		state.strStrategy = "test";
		state.exchange    = ex.GetSnapshot();
		const std::string strFile = (std::filesystem::temp_directory_path() / "sxe_exchange_test_state.txt").string();
		std::string strError;
		CHECK(CSimStateFile::Save(strFile, state, strError));
		SimState loaded;
		CHECK(CSimStateFile::Load(strFile, loaded, strError));
		std::filesystem::remove(strFile);

		CSimExchange copy(Rules(MarginMode::Isolated, PositionMode::Hedge), 0);
		copy.Restore(loaded.exchange);
		for(PositionSide eSide : {PositionSide::Long, PositionSide::Short})
		{
			const Position& a = ex.GetPosition(eSide);
			const Position& b = copy.GetPosition(eSide);
			CHECK(a.bOpen == b.bOpen && a.eSide == b.eSide);
			NEAR(b.dQty, a.dQty);
			NEAR(b.dAvgPrice, a.dAvgPrice);
			NEAR(b.dMargin, a.dMargin);
			NEAR(b.dRealizedPnL, a.dRealizedPnL);
		}
		NEAR(copy.GetAccount().dWallet, ex.GetAccount().dWallet);
		NEAR(copy.CycleFees(), ex.CycleFees());
		CHECK(copy.GetOpenOrders().size() == 2);
		if(copy.GetOpenOrders().size() == 2)
		{
			const LimitOrder& o = copy.GetOpenOrders()[0];
			CHECK(o.eType == OrderType::Stop && o.eSide == OrderSide::Close && o.ePositionSide == PositionSide::Short && o.bAbove && o.bAll);
		}
	}

	//spot rules of the tests: taker 0.1%, maker 0.08%, slippage 0.05%; margin and position mode are
	//given wrong on purpose: the spot market always works isolated and one-way
	ExchangeRules SpotRules()
	{
		ExchangeRules r = Rules(MarginMode::Crossed, PositionMode::Hedge, 0.0005);
		r.eMarket    = Market::Spot;
		r.dFeeTaker  = 0.001;
		r.dFeeMaker  = 0.0008;
		return r;
	}

	//spot: a buy costs its USDT in full (the leverage asked is ignored), a sell gives them back with
	//the gain or the loss; the USDT held are what is available, the equity is USDT + coins at the price
	void SpotBuySell()
	{
		CSimExchange ex(SpotRules(), 10000);
		CHECK(ex.GetRules().eMarginMode == MarginMode::Isolated && ex.GetRules().ePositionMode == PositionMode::OneWay);
		ex.Refresh(1000, 100);
		const OrderResult buy = ex.MarketBuy(1000, 10);				//qty = 1000 * 1 / 100 = 10, not 100
		CHECK(buy.bOk);
		NEAR(buy.dQty, 10);
		NEAR(buy.dFillPrice, 100.05);								//100 * (1 + 0.0005)
		NEAR(buy.dFee, 10 * 100.05 * 0.001);
		const Position& p = ex.GetPosition();
		CHECK(p.bOpen && p.eSide == PositionSide::Long);
		NEAR(p.dLeverage, 1);
		NEAR(p.dMargin, 1000.5);									//what the coins cost
		NEAR(p.dLiquidationPrice, 0);
		NEAR(ex.GetAccount().dWallet, 10000 - 1.0005);
		NEAR(ex.GetAccount().dAvailable, 10000 - 1000.5 - 1.0005);	//the USDT left
		NEAR(ex.GetAccount().dEquity, 10000 - 1000.5 - 1.0005 + 10 * 100);	//USDT + coins at 100

		//a sell of 4 coins at 120: (119.94 - 100.05) * 4 gained, the fee in USDT
		ex.Refresh(2000, 120);
		const OrderResult sell = ex.MarketSell(480, 3);				//qty = 480 / 120 = 4
		CHECK(sell.bOk);
		NEAR(sell.dQty, 4);
		NEAR(sell.dFillPrice, 119.94);								//120 * (1 - 0.0005)
		NEAR(p.dQty, 6);
		NEAR(p.dMargin, 1000.5 * 0.6);
		const double dCash = 10000 - 1000.5 - 1.0005 + 4 * 119.94 - 4 * 119.94 * 0.001;
		NEAR(ex.GetAccount().dAvailable, dCash);
		NEAR(ex.GetAccount().dEquity, dCash + 6 * 120);

		//a sell larger than what is held sells it all and opens nothing
		const OrderResult all = ex.MarketSell(100000, 1);
		CHECK(all.bOk);
		NEAR(all.dQty, 6);
		CHECK(!ex.AnyOpen());
		const double dEnd = dCash + 6 * 119.94 - 6 * 119.94 * 0.001;
		NEAR(ex.GetAccount().dWallet, dEnd);
		NEAR(ex.GetAccount().dAvailable, dEnd);
		CHECK(ex.GetStats().nClosed == 1 && ex.GetStats().nWins == 1);

		const std::vector<ExchangeEvent> v = ex.TakeEvents();
		CHECK(Count(v, ExchangeEvent::Kind::Open) == 1 && Count(v, ExchangeEvent::Kind::Reduce) == 1 &&
		      Count(v, ExchangeEvent::Kind::Close) == 1 && Count(v, ExchangeEvent::Kind::Flat) == 1);
	}

	//spot: no short, neither at market nor with a limit; a stop and a limit close sell what is held
	void SpotNoShort()
	{
		CSimExchange ex(SpotRules(), 10000);
		ex.Refresh(1000, 100);
		const OrderResult sell = ex.MarketSell(500, 1);
		CHECK(!sell.bOk && sell.strError.find("spot: nothing to sell") != std::string::npos);
		const OrderResult limit = ex.LimitSell(110, 500, 1);
		CHECK(!limit.bOk && limit.strError.find("spot: a sell limit") != std::string::npos);
		CHECK(!ex.AnyOpen() && ex.GetOpenOrders().empty());

		CHECK(ex.MarketBuy(1000, 1).bOk);
		const OrderResult stop = ex.StopClose(PositionSide::Long, 90, 0);
		CHECK(stop.bOk);
		const OrderResult take = ex.LimitReduce(PositionSide::Long, 110, 4);
		CHECK(take.bOk);
		ex.Refresh(2000, 111);										//the limit at 110 sells 4
		NEAR(ex.GetPosition().dQty, 6);
		ex.Refresh(3000, 89);										//the stop sells the other 6 at market
		CHECK(!ex.AnyOpen());
		CHECK(!ex.GetPosition(PositionSide::Short).bOpen);
		CHECK(ex.GetOpenOrders().empty());
	}

	//spot: nothing is borrowed, so no funding is paid and no crash liquidates the coins
	void SpotNoFundingNoLiquidation()
	{
		CSimExchange ex(SpotRules(), 10000);
		ex.SetSimRules(true, 0.01, 2);								//1% every 8 hours, liquidation on: ignored
		ex.SetMaintenanceTiers(Tiers());
		ex.ApplyFunding(0, 100);
		ex.Refresh(0, 100);
		CHECK(ex.MarketBuy(9000, 1).bOk);
		const double dWallet = ex.GetAccount().dWallet;
		ex.ApplyFunding(8 * 3600, 100);
		ex.ApplyFunding(16 * 3600, 100);
		NEAR(ex.GetAccount().dWallet, dWallet);
		NEAR(ex.GetStats().dFundingPaid, 0);
		NEAR(ex.MaintenanceMargin(1e6), 0);

		ex.Refresh(17 * 3600, 0.5);									//-99.5%: the coins are still there
		CHECK(ex.AnyOpen());
		CHECK(!ex.TakeLiquidated());
		CHECK(ex.GetStats().nLiquidations == 0);
		CHECK(ex.GetAccount().dEquity > 0);
	}

	//spot: a buy of all the USDT buys what the USDT and its fee allow, no more (nothing borrowed)
	void SpotAllCash()
	{
		CSimExchange ex(SpotRules(), 1000);
		ex.Refresh(1000, 100);
		const OrderResult buy = ex.MarketBuy(1000, 5);
		CHECK(buy.bOk);
		const double dFill = 100.05;
		//qty: the most, at the step of 0.001, with qty * fill * (1 + fee) <= 1000
		const double dQty = std::floor(1000 / (1 + 0.001 * 1.0005) / dFill / 0.001 + 1e-9) * 0.001;
		NEAR(buy.dQty, dQty);
		const double dLeft = 1000 - dQty * dFill * (1 + 0.001);
		NEAR(ex.GetAccount().dAvailable, dLeft);
		CHECK(dLeft >= 0 && dLeft < 0.001 * dFill * (1 + 0.001) + 1e-9);
		CHECK(!ex.MarketBuy(10, 1).bOk);							//no USDT left: refused
	}

	//spot: a buy limit reserves its USDT and fee (leverage ignored) and fills at its price
	void SpotLimitBuy()
	{
		CSimExchange ex(SpotRules(), 1000);
		ex.SetLimitRules(true, 0.002);
		ex.Refresh(1000, 100);
		const OrderResult limit = ex.LimitBuy(90, 450, 3);			//qty = 450 / 90 = 5, not 15
		CHECK(limit.bOk);
		NEAR(limit.dQty, 5);
		NEAR(ex.GetAccount().dAvailable, 1000 - 5 * 90 - 5 * 90 * 0.0008);
		const OrderResult big = ex.LimitBuy(80, 600, 1);			//600 + fee > what is left: refused
		CHECK(!big.bOk && big.strError == "insufficient USDT available");
		ex.Refresh(2000, 89.7);										//through the limit by 0.2%
		const Position& p = ex.GetPosition();
		CHECK(p.bOpen);
		NEAR(p.dQty, 5);
		NEAR(p.dAvgPrice, 90);
		NEAR(ex.GetAccount().dWallet, 1000 - 5 * 90 * 0.0008);
		NEAR(ex.GetAccount().dEquity, 1000 - 5 * 90 * 0.0008 + 5 * (89.7 - 90));
	}
}

int main()
{
	ShortOpenClose();
	ShortFunding();
	OneWayFlip();
	OneWayFlipRejected();
	HedgeIsolated();
	LiquidationPrices();
	HedgeCrossNetting();
	CrossTierReduction();
	PartialReduce();
	StopLoss();
	LimitShort();
	LimitFillCrossedFullyCommitted();
	HedgeKeepsBoth();
	LiquidationIsClosed();
	FundingTimes();
	FundingMultiplier();
	FillsInPriceOrder();
	FeedGap();
	FeedDirtyData();
	OldStateFunding();
	StateRoundTrip();
	SpotBuySell();
	SpotNoShort();
	SpotNoFundingNoLiquidation();
	SpotAllCash();
	SpotLimitBuy();

	std::printf("%d checks, %d failed\n", nChecks, nFailed);
	return nFailed == 0 ? 0 : 1;
}
