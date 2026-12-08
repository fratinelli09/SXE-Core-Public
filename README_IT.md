# SXE Core - Strategy eXecution Engine

Motore C++17 che esegue strategie di trading caricate come librerie esterne, con un
simulatore realistico dei futures perpetui con margine in USDT. Si usa come programma o
incorporato da C++, C, Python o CMake, su Linux e Windows.

![Equity e drawdown di un bot DCA con leva, BTCUSDT 2023-2024](docs/case_study/equity.svg)

**Caso di studio (in inglese): [What a backtest hides](docs/case_study.md).** Un bot DCA con
leva chiude in profitto 380 cicli su 380 e guadagna +1003% in due anni, ma ad agosto 2024 il
conto è al 66,9% sotto il massimo. Sulle sole chiusure delle candele lo stesso bot dà +805%,
senza costi +1475%: sono i dettagli della simulazione a decidere il numero.

```python
import sys; sys.path.insert(0, "Target/Bin")
import sxe
r = sxe.run("Target/Config/EngineConfig.ini", files=False)
print(f"rendimento {r.return_pct:+.2f}%, drawdown massimo {r.max_drawdown_pct:.2f}%")
```

Pacchetto Windows pronto all'uso in ogni [release](https://github.com/fratinelli09/SXE-Core-Public/releases/latest).
61 test nella CI su Linux arm64 e Windows x64. Versione 3.0.1 (modifiche in
[CHANGELOG](CHANGELOG.md), in inglese) - [English version](README.md)

La strategia è compilata come libreria separata (`.so` su Linux, `.dll` su Windows) e non sa
da dove arrivano i prezzi.
Il motore la carica all'avvio, ne controlla l'interfaccia, le passa i dati del mercato passo
dopo passo ed esegue i suoi ordini su un exchange simulato che riproduce le regole di uno
vero: posizioni long e short (one-way o hedge), ordini a mercato, limite e stop, chiusure
parziali, commissioni taker e maker, slippage, margine isolated/crossed, margine di
mantenimento a scaglioni, funding e liquidazione. Oppure il mercato spot: le monete comprate
con gli USDT posseduti, senza leva, short, funding e liquidazione.


## Punti di forza

### Strategie come plugin
Si scrive una classe, si aggiunge una macro, si compila una libreria condivisa. Il motore rifiuta le
librerie che non sono strategie o che sono state compilate con un'altra versione
dell'interfaccia. Le strategie si possono compilare anche fuori dal progetto con una sola
funzione CMake, oppure scrivere in C semplice su `sxe_strategy.h` e compilare con qualsiasi
compilatore: vedi [Strategie in C](#strategie-in-c).

### Motore deterministico a thread unico
Un passo = dati -> funding -> exchange -> `Run()` della strategia.
Stessi dati, stesso risultato al centesimo: verificato dai test golden.

### Simulazione realistica dei futures
Sul modello di Bitget BTCUSDT perpetuo, tutto configurabile.

- posizioni long e short; modalità one-way (un ordine opposto riduce la posizione e, se più
  grande, la gira) o hedge (long e short insieme, ognuna con prezzo medio, margine e
  liquidazione suoi)
- ordini a mercato con commissione taker e slippage; ordini limite (acquisto, vendita,
  chiusura, chiusura parziale) con commissione maker e senza slippage, eseguiti al loro prezzo
  quando il mercato li supera di un tick (o appena li tocca), con il margine delle aperture
  prenotato; ordini stop (stop loss, take profit a trigger) che chiudono a mercato
- chiusure parziali (reduce-only): PnL realizzato sulla parte chiusa, margine liberato in
  proporzione
- passo della quantità, quantità minima, valore minimo dell'ordine
- margine isolated o crossed
- margine di mantenimento a scaglioni progressivi (ogni fascia della posizione paga il tasso
  del suo scaglione) e calcolo del prezzo di liquidazione scaglione per scaglione, anche con
  long e short insieme in crossed
- funding agli orari di un file storico (ogni 8, 4, 2 o 1 ore), con un tasso di riserva ogni 8
  ore e un moltiplicatore di quanto si paga per le prove di stress: con il tasso positivo il
  long paga e lo short incassa
- gli ordini raggiunti dallo stesso prezzo si eseguono nell'ordine in cui il prezzo li incontra
- liquidazione: in isolated si perde il margine della posizione e si continua; in crossed
  prima si compensano long e short (hedge) e si scende di uno scaglione alla volta, e solo se
  non basta si perde il conto e la simulazione si ferma

### Mercato spot
`[EXCHANGE] market = spot` simula il mercato spot dello stesso simbolo, per le strategie che
accumulano la moneta (DCA, acquisti periodici) senza prestiti.

- un acquisto costa per intero i suoi USDT: la leva chiesta dalla strategia è ignorata (il motore
  lo segnala una volta) e non si compra oltre gli USDT disponibili, commissione compresa
- una vendita vende le monete possedute, al massimo tutte: niente short (una vendita senza
  monete o un `LimitSell` sono rifiutati con il motivo)
- niente funding e niente liquidazione: un crollo abbassa il valore delle monete, non le toglie
- stessi ordini, commissioni (in USDT), slippage, passo della quantità e valore minimo dei futures
- l'equity è gli USDT più le monete al prezzo corrente; la strategia legge il mercato in
  `ExchangeRules::eMarket` (C: `sxe_rules.market`)
- le impostazioni di una strategia dicono i mercati per cui è scritta nella riga
  `# Markets: futures, spot` sotto il titolo (i due esempi valgono per entrambi; SXE Studio mostra
  una strategia sui mercati che nomina, futures se la riga manca). Il Template sullo spot è solo
  long: `direction = short` o `both` ferma la corsa all'avvio con il motivo

### Percorso del prezzo dentro la candela
Ogni candela viene percorsa come una sequenza di tick (solo chiusura, secondo la direzione,
prima il minimo o prima il massimo) con tick intermedi facoltativi: ordini e liquidazioni
avvengono dentro la candela. La strategia vede solo candele chiuse: niente prezzi futuri.
Se nei dati mancano candele il percorso riparte dalla candela successiva: nessun ordine viene
eseguito a prezzi che nessuno conosce.

### Archivio dei cicli
Un ciclo va dalla prima apertura a quando non resta nessuna posizione aperta (in one-way
girare la posizione chiude un ciclo e apre il successivo). Alla chiusura il motore crea
`Backup/b<N>` con il riepilogo `result.txt`, ci sposta tutti i file di log del ciclo e
aggiunge una riga a `total_result.txt`.

### Ripresa
Si ferma una simulazione con Ctrl+C e la si riprende dopo: il risultato è identico a una
corsa senza interruzioni.

### Cartella dei dati e periodo configurabili
I dati storici possono stare in qualsiasi cartella (`[PATH] data`). Il periodo da simulare
si indica per mese (2023-01 -> 2025-10) o per giorno, con un avviso se i dati non lo coprono.

### Configurazione rigorosa
Ogni chiave viene controllata all'avvio e gli errori vengono segnalati tutti insieme.

### Incorporabile
Lo stesso motore è anche una libreria condivisa con interfaccia C (`libSXE.so` su Linux,
`SXE.dll` su Windows, `sxe.h`), per usarlo da altri programmi e linguaggi: vedi [Usare SXE Core come libreria](#usare-sxe-core-come-libreria).
Dai progetti CMake con `find_package(SXE)`.
Da Python con `import sxe`: vedi [Usare SXE Core da Python](#usare-sxe-core-da-python).

### Veloce
Circa 700.000 passi al secondo su un Raspberry Pi 4: due anni di candele da 1 ora con i tick
dentro la candela girano in 0,2 secondi (Template, 439 ordini). Ogni ordine scrive una riga nel
registro e ogni ciclo sposta dei file: le strategie con molti ordini sono più lente, e così
Windows, dove aprire un file costa molto di più (la stessa corsa richiede qualche secondo).

### Testato
61 test CTest su dati di mercato reali fissi (BTCUSDT 2023-2024) e su candele costruite a
mano, eseguiti da GitHub Actions a ogni push su Linux arm64 (GCC 14) e Windows x64 (MSVC), con
gli stessi riferimenti golden su entrambi.


## Come funziona

```
    file candele + funding
              |
              v
       +-------------+       +---------------------------------------+
       |  Data feed  | ----> |  Motore (thread unico), a ogni passo: |
       |  tick dentro|       |    1. prossimo tick                   |
       |  la candela |       |    2. funding, quando è dovuto        |
       +-------------+       |    3. exchange: equity, liquidazione  |
                             |    4. strategia.Run(ctx)              |
                             |    5. archivio cicli chiusi, stato    |
                             +---------------------------------------+
                                  |              |              |
                                  v              v              v
                         +--------------+  +-----------+  +---------------+
                         |  Exchange    |  | Strategia |  |  Target/Log   |
                         |  simulato    |  | plugin    |  |  Target/Backup|
                         |  commissioni,|  | libX.so   |  |               |
                         |  margine,    |  |           |  |               |
                         |  scaglioni   |  |           |  |               |
                         +--------------+  +-----------+  +---------------+
```

La strategia implementa cinque metodi, chiamati in quest'ordine:

| Metodo | Quando | Cosa fa |
|---|---|---|
| `GetInfo()` | una volta | nome, versione, descrizione |
| `LoadConfig(percorso)` | una volta | legge il suo `.ini` |
| `Init(InitContext)` | una volta | conto e posizione iniziali, regole dell'exchange, cartelle di log e backup |
| `Run(StepContext&)` | ogni passo | decide, piazza gli ordini con `ctx.orders`, ritorna |
| `Term()` | una volta | salvataggi finali e riepilogo |

`Run()` esegue un passo e ritorna: il ciclo è del motore. La strategia non legge l'orologio,
non usa la rete e non parla direttamente con l'exchange. Tempo, prezzi, conto e posizione
arrivano nel contesto; gli ordini passano da `ctx.orders`, in modo sincrono:

| Ordine | Significato |
|---|---|
| `MarketBuy(usdt, leva)` | acquisto a mercato: apre o aumenta il long (one-way: prima riduce uno short aperto) |
| `MarketSell(usdt, leva)` | vendita a mercato: apre o aumenta lo short (spot: vende le monete possedute) |
| `Close()` | chiude tutte le posizioni aperte a mercato |
| `ClosePosition(lato)`, `Reduce(lato, qty)` | chiude la posizione di un lato, o una sua parte (reduce-only) |
| `LimitBuy(prezzo, usdt, leva)` | acquisto limite sotto il mercato (commissione maker) |
| `LimitSell(prezzo, usdt, leva)` | vendita limite sopra il mercato (apre o aumenta lo short; non sullo spot) |
| `LimitClose(prezzo)` | chiusura limite di tutta la posizione: sopra il mercato per un long, sotto per uno short |
| `LimitReduce(lato, prezzo, qty)` | chiusura limite di una parte della posizione (take profit parziale) |
| `StopClose(lato, trigger, qty)` | stop loss o take profit: al trigger chiude a mercato (qty 0 = tutta) |
| `Move(id, prezzo)`, `Cancel(id)`, `CancelAll()` | modifica o cancella gli ordini aperti |

Ogni esito dice il tipo di ordine (mercato, limite o stop), il tasso di commissione e l'id
dell'ordine. Il contesto ha `ctx.position` (one-way: la posizione aperta, long o short) e
`ctx.longPosition`, `ctx.shortPosition` (hedge); gli ordini aperti sono in `ctx.vOpenOrders`,
quelli eseguiti dal passo precedente in `ctx.vFills`. Alla liquidazione l'exchange cancella
gli ordini della posizione.


## Avvio rapido

### Windows, pronto all'uso
Ogni release ha `SXE-Core-windows-x64.zip`: si estrae e si lancia `Bin\SXE.exe`. Contiene il
motore, la strategia e la configurazione di esempio, i dati di prova e l'interfaccia C
(`SXE.dll`, `SXE.lib`, `Include\sxe.h`). Serve il Microsoft Visual C++ Redistributable (x64),
già presente sulla maggior parte dei sistemi.

### Compilare su Linux
Requisiti: CMake 3.16 o successivo, un compilatore C++17 (provato con GCC 14 su Raspberry Pi
OS 64 bit).

```sh
./comp_All.sh test        # compila, installa in Target/ e lancia i test
Target/Bin/SXE            # esegue la strategia di esempio sui dati inclusi nel repository
```

`Target/Bin/SXE percorso/altro.ini` usa un'altra configurazione. Una riga di stato mostra
data, avanzamento, prezzo ed equity. Alla fine il motore stampa un riepilogo (rendimento,
drawdown massimo, cicli, liquidazioni, commissioni, funding, passi al secondo) e lascia una
cartella `Target/Backup/b<N>` per ciclo.

Opzioni di compilazione:

```sh
./comp_All.sh             # build Release
./comp_All.sh debug       # build Debug
./comp_All.sh test        # build Release + test
./comp_All.sh clean       # cancella la cartella di lavoro di CMake CMakeWork/
```

### Compilare su Windows
Requisiti: Visual Studio 2022 con "Sviluppo di applicazioni desktop con C++". Da un
"x64 Native Tools Command Prompt", nella cartella del progetto:

```bat
cmake -S . -B CMakeWork -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build CMakeWork
ctest --test-dir CMakeWork
cmake --install CMakeWork
Target\Bin\SXE.exe
```


## Esempio di risultato

La strategia di esempio (Template, incrocio delle medie mobili 20/50) sui dati inclusi nel
repository: BTCUSDT 1h, 2023-2024, capitale iniziale 5000 USDT, margine isolato.
`Target/Bin/SXE` stampa:

```text
Simulation finished (end of data) at 2025-01-01 00:00: equity 7624.45 USDT (+52.49% on the
initial capital), drawdown max -18.52%, closed cycles 219 (in profit 82), liquidations 0,
orders 439, rejected 0, fees 856.09 USDT, funding 410.29 USDT, last cycle still open
(archived); 136901 steps in ...
```

Equity e drawdown alla chiusura di ogni ciclo, da `Target/Backup/total_result.txt`
(il -18.52% qui sopra conta anche le posizioni aperte, tick per tick):

![Equity e drawdown della strategia Template](docs/equity_template.svg)

Il grafico è disegnato da `python3 docs/equity_chart.py Target/Backup/total_result.txt out.svg`
(solo libreria standard), anche per le proprie simulazioni.

Il Template mostra come si scrive una strategia; non è una strategia con cui fare trading.

Un secondo esempio, `SimpleDca` (un bot DCA con ordini di sicurezza e take profit), è la
strategia del [caso di studio](docs/case_study.md) (in inglese): `library = SimpleDca` e
`config = ../Config/SimpleDca.ini` in `EngineConfig.ini`.


## Usare i propri dati

In `Target/Config/EngineConfig.ini`:

```ini
[PATH]
data = /percorso/dei/tuoi/MarketData     ; cartella dei dati storici

[SIMULATION]
data_file    = BTCUSDT_1h.csv            ; nella cartella dei dati (o percorso assoluto)
funding_file = BTCUSDT_funding.csv       ; nella cartella dei dati, vuoto = funding_rate fisso
start_date   = 2023-01
end_date     = 2025-10
```

I percorsi relativi di `EngineConfig.ini` partono da `Target/Bin`, quindi il motore funziona
da qualunque cartella venga lanciato.

Formato dei file:

```
candele   date;time(UTC);open;high;low;close;volume
          2023-01-01;00:00;16541.77;16545.7;16508.39;16529.67;4364.8357

funding   timestamp,funding_rate
          2023-01-01 00:00,0.00010000
```


## Scrivere una strategia

1. Copiare `file/Strategies/Template` (incrocio di medie mobili) in una nuova cartella e
   rinominare la classe e `NAME` nel suo `CMakeLists.txt`. Copiare
   `Target/Config/Template.ini` come configurazione della nuova strategia.

2. Implementare i metodi di `CStrategyBase` (`file/SDK/StrategyBase.h`).

3. Lasciare la macro di esportazione in fondo al `.cpp`:

   ```cpp
   SXE_EXPORT_STRATEGY(CMiaStrategia)
   ```

4. Ogni cartella di `file/Strategies` con un `CMakeLists.txt` viene compilata da sola.
   Oppure la si compila in un progetto separato, con SXE Core già installato:

   ```cmake
   cmake_minimum_required(VERSION 3.16)
   project(MieStrategie CXX)
   include(<cartella di SXE>/cmake/SXEStrategy.cmake)
   sxe_add_strategy(NAME Mia SOURCES CMiaStrategia.cpp CONFIG Mia.ini)
   ```

   Questo installa `libMia.so` (Windows: `libMia.dll`) in `Target/Bin/Strategies` e `Mia.ini`
   in `Target/Config`.

5. Selezionarla in `EngineConfig.ini`:

   ```ini
   [STRATEGY]
   library = Mia
   config  = ../Config/Mia.ini
   ```

   Un nome senza estensione diventa `libMia.so` su Linux e `libMia.dll` su Windows, così la
   stessa configurazione va bene per entrambi; si può scrivere anche il nome completo del file.

I file che la strategia scrive in `InitContext::strLogDir` vengono archiviati con il ciclo
automaticamente.

Una strategia che salva un suo stato (per esempio accanto al suo `.ini`) lo ricarica solo se
`InitContext::bResume` è true, cioè quando il motore riprende una simulazione salvata. Se
è false la corsa parte da capo e lo stato lasciato da una corsa precedente va ignorato.

### Strategie in C

[`file/SDK/sxe_strategy.h`](file/SDK/sxe_strategy.h) è un contratto in C semplice tra il motore
e una strategia: una libreria che esporta `sxe_strategy_api_version`, `sxe_strategy_create`,
`_info`, `_load_config`, `_init`, `_step`, `_term`, `_error` e `_destroy` viene caricata come
una strategia C++. Le serve solo quell'header (installato in `Target/Include`, `SXE::Strategy`
con `find_package(SXE 3.0)`), non collega il motore e si compila con qualsiasi compilatore
(MSVC, MinGW, clang, gcc) o si scrive in qualsiasi linguaggio che esporti funzioni C. Gli
ordini passano dalle funzioni di `sxe_host` durante `sxe_strategy_step()`, con gli stessi
esiti di `ctx.orders`. Anche la strategia dei test è scritta in C
(`file/Tests/TestStrategy/TestStrategyC.c`) e dà gli stessi cicli di quella C++ in ogni test
golden.


## Usare SXE Core come libreria

Oltre al programma `SXE`, la build produce `libSXE.so` (Windows: `SXE.dll`): lo stesso
motore dietro un'interfaccia C, [`file/Api/Include/sxe.h`](file/Api/Include/sxe.h), usabile da qualunque
linguaggio sappia chiamare funzioni C (C, C++ con qualsiasi compilatore, Python, C#, Rust, ...).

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
    sxe_engine_set_option(e, SXE_OPT_ARCHIVE, 0);        /* niente cartelle b<N> */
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

Su Windows (x64 Native Tools Command Prompt):

```bat
cl main.c /I file\Api\Include Target\Bin\SXE.lib
set PATH=%CD%\Target\Bin;%PATH%
main.exe
```

Windows trova `SXE.dll` e le DLL del motore che le servono solo accanto al programma o nel
`PATH`: si copia il programma in `Target\Bin` o si aggiunge quella cartella al `PATH`, come
sopra.

Con CMake, la build installa anche un pacchetto: `Target/Include/sxe.h` e
`Target/cmake/SXEConfig.cmake` (nel pacchetto Windows: `Include` e `cmake`). Un altro progetto
CMake lo usa con:

```cmake
find_package(SXE 3.0 REQUIRED)       # cmake -DCMAKE_PREFIX_PATH=<percorso>/Target ...
add_executable(main main.c)
target_link_libraries(main PRIVATE SXE::SXE)
```

`SXE::SXE` porta con sé l'header e la libreria. Su Linux il programma compilato da CMake trova
`libSXE.so` da solo; su Windows `SXE.dll` deve comunque stare accanto al programma o nel `PATH`
(la cartella è nella variabile `SXE_BIN_DIR`).

- Un motore = una corsa: si configura, `sxe_engine_run()`, si legge il risultato, si
  distrugge. Più motori possono girare insieme, ognuno nel suo thread.
- Configurazione: le sezioni e le chiavi di `EngineConfig.ini`, da file
  (`sxe_engine_load_config`), una per una (`sxe_engine_set`) o entrambe. Stessi controlli del
  programma `SXE`; tutti gli errori si leggono con `sxe_engine_error()`. I percorsi relativi
  partono dalla cartella di `libSXE.so` / `SXE.dll` (`Target/Bin`), come per `SXE`.
- Callback per i messaggi di log, per l'avanzamento (ogni N passi), per ogni ciclo chiuso,
  per ogni esecuzione (`sxe_engine_on_fill`: apertura, riduzione, chiusura, liquidazione,
  liquidazione parziale) e per ogni candela chiusa (`sxe_engine_on_candle`: equity, saldo,
  drawdown, posizioni long e short).
- `sxe_engine_set_candles()` passa le candele dalla memoria invece che da un file CSV.
- Opzioni per spegnere archivio, file di stato, registro ordini e file di log, per i
  programmi a cui servono solo i numeri.
- `sxe_engine_stop()` da un altro thread (o da una callback) chiude la corsa normalmente.

I test fanno girare i riferimenti golden anche attraverso l'interfaccia C, da programmi scritti
in C (`file/Tests/Api`).


## Usare SXE Core da Python

[`file/Python/sxe.py`](file/Python/sxe.py) esegue il motore da Python attraverso
l'interfaccia C, con `ctypes`: un solo file, niente da compilare e nessuna dipendenza, Python
3.8 o successivo. La build lo installa accanto alla libreria, in `Target/Bin` (nel pacchetto
Windows: `Bin`).

```python
import sys
sys.path.insert(0, "Target/Bin")
import sxe

r = sxe.run("Target/Config/EngineConfig.ini",
            settings={"SIMULATION": {"initial_capital": 10000}},
            files=False)            # niente archivio, file di stato, registro ordini, file di log
print(f"rendimento {r.return_pct:+.2f}%, drawdown massimo {r.max_drawdown_pct:.2f}%, cicli {r.cycles}")
```

Con callback e opzioni:

```python
with sxe.Engine() as eng:
    eng.load_config("Target/Config/EngineConfig.ini")
    eng.set("EXCHANGE", "slippage", 0.0001)
    eng.options(archive=False, progress_every=5000)
    eng.on_cycle(lambda c: print(c.cycle, c.closed_by, f"{c.growth_pct:+.2f}%"))
    eng.on_progress(lambda p: print(p.time, p.equity))
    r = eng.run()
```

Con pandas (non richiesto da `sxe.py`), `r.cycle_list` diventa una tabella con una riga per
ciclo, come `total_result.txt`, e le date come `datetime64` in UTC:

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

`df[df.closed_by == "liquidation"]` dà solo le liquidazioni.

- `Result`, `Cycle` e `Progress` sono dataclass con i campi di `sxe.h`; le date sono
  `datetime` in UTC.
- Gli errori sono eccezioni: `sxe.ConfigError`, `sxe.SetupError`, `sxe.RunError`, ... con il
  testo di `sxe_engine_error()`. Un'eccezione sollevata in una callback ferma la corsa ed esce
  da `run()`.
- Ctrl+C durante `run()` chiude la corsa come il programma `SXE` e poi solleva
  `KeyboardInterrupt`; `eng.stop()` funziona da qualunque thread.
- `run()` rilascia il GIL: più motori in thread diversi girano in parallelo.
- La libreria è quella accanto a `sxe.py`; `sxe.load(percorso)` o la variabile d'ambiente
  `SXE_LIBRARY` ne scelgono un'altra.

I test fanno girare i riferimenti golden anche da Python (`file/Tests/Python`).


## Configurazione

`Target/Config/EngineConfig.ini`, ogni chiave è commentata nel file:

| Sezione | Contenuto |
|---|---|
| `[ENGINE]` | modalità (SIM), simbolo |
| `[STRATEGY]` | libreria della strategia e suo file di configurazione |
| `[PATH]` | cartelle Log, Backup e dati storici |
| `[EXCHANGE]` | mercato (futures o spot), modalità di margine, modalità delle posizioni (one-way o hedge), commissioni taker e maker, slippage, scaglioni del margine di mantenimento, passo della quantità, valore minimo dell'ordine |
| `[SIMULATION]` | periodo, capitale iniziale, file dei prezzi e del funding, funding di riserva e moltiplicatore, percorso dentro la candela, quando si esegue un ordine limite, liquidazione sì/no, ripresa, file di stato e degli ordini |
| `[LOG]` | messaggi info / warning / error / riga sul terminale |


## Risultati

| Percorso | Contenuto |
|---|---|
| `Target/Log/` | file del ciclo in corso: `log.txt`, `error.txt`, registro degli ordini (tipo, prezzo, commissione e tasso di ogni ordine), file della strategia, stato della simulazione |
| `Target/Backup/b<N>/` | una cartella per ciclo chiuso: `result.txt` (apertura/chiusura, prezzi, crescita, drawdown, leva massima, commissioni, funding) più i file spostati da Log |
| `Target/Backup/total_result.txt` | una riga per ciclo, pronta per un foglio di calcolo, con il lato del ciclo (long, short, long+short) |


## Test

`./comp_All.sh test` lancia 61 test su dati reali fissi (`file/Tests/Data`: BTCUSDT 1h e
funding, 2023-2024) e su poche candele costruite a mano:

| Test | Verifica |
|---|---|
| `loader_not_strategy` | il motore rifiuta una libreria che non è una strategia, |
| `loader_old_api` | compilata con un'altra versione dell'interfaccia, |
| `loader_missing` | o assente |
| `config_example` | l'`EngineConfig.ini` di esempio è valido |
| `config_long_path`, `config_line_too_long` | un percorso più lungo di 200 caratteri viene accettato; una riga oltre il limite (4094 caratteri) viene segnalata come troppo lunga |
| `golden_template` | la strategia Template dà esattamente il risultato di riferimento |
| `golden_simpledca` | la strategia SimpleDca del caso di studio dà esattamente il risultato di riferimento |
| `golden_isolated` | ordini dentro la candela, funding, liquidazione (margine isolated) |
| `golden_crossed` | lo stesso con margine crossed |
| `golden_low_first` | percorso estremo dentro la candela: prima il minimo |
| `golden_high_first` | percorso estremo dentro la candela: prima il massimo |
| `golden_bitget` | parametri reali dell'exchange: margine a scaglioni, slippage basso, moltiplicatore del funding |
| `golden_limit` | acquisto limite e chiusura limite, la chiusura spostata quando cambia il prezzo medio |
| `golden_short`, `golden_short_crossed`, `golden_short_limit` | la strategia dei test dal lato short: liquidazioni isolated e crossed, vendita limite e chiusura limite |
| `golden_hedge`, `golden_hedge_crossed`, `golden_hedge_stop` | long e short insieme (hedge): isolated, crossed con gli scaglioni di Bitget e la compensazione, stop loss |
| `golden_template_both` | il Template long e short (`direction = both`): a ogni incrocio la posizione viene girata |
| `golden_*_c` | le stesse corse golden con la strategia dei test scritta in C (`sxe_strategy.h`) |
| `loader_c_incomplete` | il motore rifiuta una strategia C che non esporta tutte le funzioni, dicendo quali |
| `no_liquidation_warning` | con `liquidation = 0` il motore avvisa quando l'equity va sotto zero: il risultato non è realistico |
| `resume` | una corsa fermata a metà candela e ripresa dà gli stessi cicli di una senza interruzioni |
| `resume_limit` | lo stesso con ordini limite aperti |
| `resume_hedge` | lo stesso in hedge con ordini limite e stop aperti su tutti e due i lati |
| `limit_through` | candele costruite a mano: un limite solo toccato non viene eseguito, uno superato di un tick sì al suo prezzo con la commissione maker |
| `limit_touch` | lo stesso con `limit_fill = touch`: eseguito appena toccato |
| `golden_spot_simpledca`, `golden_spot_limit` | la strategia SimpleDca e la strategia di test con i limiti sul mercato spot |
| `spot_leverage`, `spot_no_short` | spot: la leva chiesta è segnalata ed eseguita a 1; una vendita senza monete è rifiutata |
| `template_spot_long`, `template_spot_both` | il Template sullo spot: long gira, long e short si ferma all'avvio con il motivo |
| `config_spot_crossed`, `config_bad_market` | spot con margine crossed o modalità hedge, e un mercato sconosciuto, sono errori di configurazione |
| `multirun_golden_template` | più motori nello stesso processo: una corsa completa, una che non scrive file e 4 in parallelo danno gli stessi numeri |
| `multirun_golden_isolated` | lo stesso con le liquidazioni |
| `exchange_positions` | l'exchange simulato con valori calcolati a mano: mercato spot (acquisto e vendita, tutti gli USDT, acquisto limite, niente short, funding o liquidazione), short, inversione in one-way, hedge, prezzi di liquidazione, compensazione e riduzione di scaglione in crossed, chiusure parziali, stop, ordine delle esecuzioni, orari e moltiplicatore del funding, buchi e righe sporche nei dati, stato salvato e ricaricato |
| `api_golden_template`, `api_golden_isolated`, `api_golden_limit` | le stesse corse golden attraverso l'interfaccia C (`libSXE.so` / `SXE.dll`) da un programma scritto in C |
| `api_checks` | interfaccia C: callback (anche esecuzioni e candele), candele dalla memoria, opzioni senza file, configurazione senza file, arresto, tutti i codici di errore |
| `python_golden_template`, `python_golden_isolated`, `python_golden_limit` | le stesse corse golden da Python (`sxe.py`) |
| `python_checks` | `sxe.py`: callback, dataclass, tabella pandas, `files=False`, eccezioni, arresto, Ctrl+C, 4 motori in thread paralleli |
| `cmake_package` | un programma fuori da SXE Core compilato con `find_package(SXE)`: installazione, configurazione, compilazione, avvio |
| `benchmark` | passi al secondo (solo misura) |

I test golden confrontano ogni ciclo con i riferimenti in `file/Tests/Golden`: qualsiasi
modifica al simulatore che cambia anche un solo ciclo li fa fallire. Dopo una modifica
voluta i riferimenti si rigenerano (e vanno ricontrollati) con:

```sh
SXE_UPDATE_GOLDEN=1 ctest --test-dir CMakeWork -R golden
```


## Struttura del progetto

| Cartella | Contenuto |
|---|---|
| `file/` | tutti i sorgenti, una cartella per componente (vedi [file/README.md](file/README.md)) |
| `file/Api` | interfaccia C: `sxe.h` e `libSXE.so` / `SXE.dll` |
| `file/Python` | `sxe.py`: SXE Core da Python |
| `file/Engine` | ciclo del motore, caricamento della strategia, archivio dei cicli, stato |
| `file/Exchange` | interfaccia dell'exchange ed exchange simulato |
| `file/DataFeed` | interfaccia dei dati e lettore CSV con i tick nella candela |
| `file/SDK` | gli unici header che servono a una strategia (C++), e `sxe_strategy.h` (C) |
| `file/Settings` | configurazione e lettore INI |
| `file/Common` | logger, thread, date, tipi comuni |
| `file/Strategies/Template` | strategia di esempio |
| `file/Strategies/SimpleDca` | esempio di DCA, la strategia del caso di studio |
| `file/Tests` | test, dati fissi, riferimenti golden |
| `cmake/` | `sxe_add_strategy`, anche per strategie fuori dal progetto; `SXEConfig.cmake.in`, il pacchetto CMake |
| `docs/` | grafico di esempio e `equity_chart.py`, che lo disegna da `total_result.txt`; il caso di studio (`case_study.md`, `case_study.py`) |
| `Target/Config` | configurazione di esempio: `EngineConfig.ini`, `Template.ini`, `SimpleDca.ini` |
| `Target/Bin`, `Include`, `cmake`, `Log`, `Backup` | create dalla compilazione e dalle esecuzioni (non sono nel repository) |


## Limiti della versione pubblica

- Solo simulazione: `mode = REAL` è riservato al trading reale, che non fa parte di questa
  versione.
- Un simbolo per avvio.
- Linux e Windows x64; macOS non è provato.


## Versione pubblica e versione privata

Questo repository è la versione pubblica di SXE Core. La versione privata dell'autore è costruita
sopra questo motore: lo stesso simulatore, le stesse interfacce per le strategie (C++ e C), le
stesse interfacce C e Python e gli stessi risultati. Le correzioni del simulatore si fanno qui e
poi si portano nella versione privata. La versione privata aggiunge il tuning dei parametri, il versamento
periodico (una cifra fissa aggiunta al saldo ogni giorno, settimana o mese) e le strategie
dell'autore. Per informazioni sulla versione privata vedi
[Contatti](#contatti).

### Tuning dei parametri - versione privata
SXE_Tune, programma separato: fa girare in parallelo tante simulazioni della stessa
strategia con parametri diversi e le mette in classifica. Ricerca a griglia, casuale e a
zoom (prima larga, poi stretta sui migliori); regole tra i parametri scritte come formule con
un nome, con un riepilogo da controllare prima di partire; vincoli, classifica e il `.ini`
migliore pronto per SXE. I migliori vengono poi controllati su periodi non usati per il
tuning e con i valori vicini dei parametri: la scelta robusta è quella col caso peggiore più
alto. Il motore pubblico ha quello che serve a un programma così: più motori nello stesso
processo, candele lette una volta e condivise, corse che non scrivono file.

### SXE Studio - in sviluppo
SXE Core sta per essere incorporato in SXE Studio, un'applicazione desktop per Windows e
Linux che funziona interamente sul PC dell'utente. Riunisce grafici di mercato (più
timeframe dello stesso asset, su più monitor), replay candela per candela dei dati storici,
backtest e ottimizzazione dei parametri, tutto alimentato da SXE Core, così che le strategie
si progettano, si provano e si ottimizzano in un unico posto e restano private del loro
autore. I dati storici vengono scaricati dall'utente da fonti pubbliche; il progetto non
ospita nulla. SXE Core resta un motore separato che funziona da solo, come programma o come
libreria.


## Contatti

Francesco Tinelli - [LinkedIn](https://www.linkedin.com/in/francesco-tinelli)

Scrivimi per domande su SXE Core, per il permesso di usarlo a fini commerciali
(vedi [Licenza](#licenza)) o per informazioni sulla versione privata.
Le segnalazioni di bug sono benvenute come issue su GitHub.


## Licenza

Copyright (c) 2026 Francesco Tinelli

SXE Core è distribuito con la licenza PolyForm Noncommercial 1.0.0 (vedi [LICENSE](LICENSE)):
si può studiare, usare e modificare liberamente per qualsiasi scopo non commerciale; l'uso
commerciale richiede il permesso dell'autore.

Il parser INI è [inih](https://github.com/benhoyt/inih) di Ben Hoyt, licenza BSD-3-Clause,
vedi `file/Settings/LICENSE_inih.txt`.


## Avvertenza

Questo software è uno strumento di simulazione e ricerca. Non è una consulenza
finanziaria. I risultati passati, simulati o reali, non garantiscono quelli futuri. Il
trading di derivati con leva può far perdere più del capitale iniziale.
