# Mr. Recko UZ-303

Emulacija sampler/efekt jedinice iz 2001. (Dr. Sample serija, „303”) kao **samostalna Windows aplikacija** (jedan `.exe`, bez instalacije; gradi se i na macOS-u i Linuxu).
Sučelje je fotorealistični render uređaja napravljen u **Blenderu**, a sav tisak na panelu (natpisi, linije, logotipi)
generiran je kao vektorska grafika i rasteriziran **Inkscapeom**. Izgled odgovara originalu u svemu osim imena:
marka je **RECKO**, model **UZ-303**, a uređaj se zove **Mr.Recko**.

> Ovo je neovisan projekt. Nije povezan s tvrtkama BOSS ni Roland niti ga one podržavaju. Nazivi su korišteni samo
> kao opis funkcionalnosti. U sučelju nema njihovih logotipa ni zaštitnih znakova.

![panel](art/preview.png)

## Što je emulirano

| Hardver | UZ-303 |
|---|---|
| polifonija 8 glasova (stereo uzorak = 2 glasa) | ✔ s krađom najstarijeg glasa |
| 8 osvijetljenih padova, banke A–D (C/D = SmartMedia kartica) | ✔ banke C/D se spremaju kao WAV u mapu „kartice” |
| 20-bitni AD/DA | ✔ kvantizacija pri samplanju |
| Standard 44,1 kHz / Long 22,05 kHz / Lo-Fi 11,025 kHz | ✔ stvarna decimacija (s namjernim aliasingom) |
| interna memorija 31 s / 63 s / 3 min 10 s | ✔ brojač „rEM”, poruka „FuL” |
| SmartMedia do 33 / 66 / 202 min | ✔ |
| uvoz WAV/AIFF | ✔ povuci datoteku na pad |
| 26 efekata, uvijek samo jedan aktivan, CTRL 1–3 u realnom vremenu | ✔ |
| 5 izravnih: FILTER+DRIVE, PITCH SHIFTER, DELAY (do ~1450 ms, sinkroniziran na tempo), VINYL SIM., ISOLATOR | ✔ |
| 21 MFX (MFX + CTRL 3 bira tip) | ✔ |
| efekt po padu (REMAIN + pad), EXT SOURCE kroz efekt | ✔ |
| resampling | ✔ RESAMPLE |
| GATE / LOOP / REVERSE, START/END/LEVEL, TIME/BPM (time-stretch) | ✔ |
| MARK (označavanje početka uživo) | ✔ |
| pattern sekvencer: snimanje u realnom vremenu, do 99 taktova, ~7500 nota, kvantizacija, TAP TEMPO | ✔ (96 PPQ) |
| ulazni/izlazni limiter („pumpanje”) | ✔ kompresor + meki limiter na izlazu |
| LINE IN / MIC / LINE OUT / PHONES / MIDI IN | ✔ ulaz zvučne kartice = LINE IN/MIC, svi MIDI ulazi = MIDI IN (note → padovi, MIDI clock → tempo i start/stop patterna) |
| kombinacije tipki pri uključivanju (inicijalizacija, protect, MIDI kanal, sync) | ✔ |

### Popis efekata
**Izravni:** Filter+Drive, Pitch Shifter, Delay, Vinyl Sim., Isolator.
**MFX (1–21):** 1 Reverb, 2 Tape Echo, 3 Chorus, 4 Flanger, 5 Phaser, 6 Tremolo/Pan, 7 Distortion, 8 Overdrive,
9 Fuzz, 10 Wah, 11 Low Boost, 12 Compressor, 13 Equalizer, 14 Lo-Fi, 15 Noise Generator, 16 Radio Tuning,
17 Slicer, 18 Ring Modulator, 19 Chromatic Pitch Shifter, 20 Voice Transformer, 21 Center Canceler.
Nazivi parametara na zaslonu prate priručnik (npr. `t32…t1` za vrijeme delaya, `P01–P16` za slicer uzorke,
imena nota za kromatski pitch).

## Preuzimanje i pokretanje (Windows)

1. Na GitHubu otvori **Actions → Windows build**, zadnje uspješno pokretanje, i preuzmi artefakt
   **Mr-Recko-UZ-303-Windows-x64** (ZIP).
2. Raspakiraj i pokreni **`Mr Recko UZ-303.exe`** (64-bitni Windows 10/11; ništa se ne instalira).
   Ako se pojavi SmartScreen upozorenje („nepoznati izdavač”): *Više informacija → Svejedno pokreni*.
3. U izborniku **Uređaj → Audio i MIDI postavke…** odaberi zvučnu karticu (izlaz, ulaz za samplanje) i MIDI ulaze.
   Za najmanje kašnjenje odaberi **ASIO** (ako tvoja zvučna kartica ima ASIO driver, ili npr. ASIO4ALL),
   inače „Windows Audio” (WASAPI) s najmanjim bufferom koji radi bez pucketanja.

### Sempliranje zvuka s računala

**Uređaj → Ulaz za sempliranje** bira što dolazi na LINE IN / MIC ulaz uređaja:

* **Ulaz zvučne kartice** – kao na originalu (linijski ulaz ili mikrofon)
* **Zvuk s računala** – sve što svira na PC-u (preglednik, YouTube, player, DAW…). Snima se preko WASAPI
  *process loopbacka* koji izostavlja samu aplikaciju, pa nema povratne veze. Treba Windows 10 verzije 2004 ili noviji.
* **Zvučna kartica + zvuk s računala** – oboje zajedno

Sempliranje ide uobičajeno: **REC** → pad → **REC** (početak) → **REC** ili pad (kraj); CTRL 3 tijekom čekanja
mijenja ulaznu razinu, a EXT SOURCE pušta zvuk s računala kroz efekt. Zvuk s računala se pri sempliranju ne
pušta ponovno na izlaz (ionako ga već čuješ).

Izbornik:

* **Uređaj** – audio/MIDI postavke, ulaz za sempliranje (zvučna kartica / zvuk s računala), uvoz WAV/AIFF datoteka na padove trenutne banke, mapa memorijske kartice, POWER, izlaz
* **Prikaz** – veličina prozora (50–150 %); prozor se može i razvlačiti mišem
* **Pomoć** – kratke upute

> Ulaz zvučne kartice se, kao na originalu, čuje na izlazu. Ako koristiš ugrađeni mikrofon i zvučnike laptopa,
> stišaj VOLUME ili koristi slušalice da ne nastane povratna veza.

## Rukovanje

**Mišem**

* **lijevi klik** = pritisak tipke (drži dok držiš miš)
* **desni klik** ili **Ctrl/Cmd + klik** = tipka ostaje *zaključana* dolje (ponovni klik je otpušta).
  Tako se rade kombinacije: npr. desni klik na **REMAIN**, zatim klik na pad → efekt na tom padu;
  desni klik **CANCEL** + **REC** → auto-trigger razina; **MFX** + okretanje **CTRL 3** → izbor MFX-a.
* **gumbi (VOLUME, CTRL 1–3)**: povlačenje gore/dolje (za cijeli okret ~450 px), **Shift** + povlačenje = 10× finije,
  kotačić miša = jedan mali korak po zarezu (1 BPM na tempu; sa Shiftom 10× manji), **dvoklik** = sredina
* klik na natpis **POWER ON** na kućištu = uključi / isključi. Ako je pri uključivanju neka tipka zaključana,
  izvodi se njena „power-on” funkcija (npr. CANCEL+DEL+REMAIN = tvornička inicijalizacija, CANCEL = protect off).
* povuci **WAV / AIFF / FLAC** na pad → uvoz u trenutnu banku (više datoteka puni sljedeće padove)
* prozor se može slobodno povećavati/smanjivati (fiksni omjer)

**Tipkovnica:** `1`–`8` padovi, `H` HOLD, `E` EXT SOURCE, `Esc` CANCEL, `Delete` TAP TEMPO, `Insert` MARK
(tipke se mogu držati, npr. Delete + tipka efekta = Effect Grab, Insert + pad = MARK s padom).

**Kartica:** banke C i D se spremaju u `Dokumenti/Mr Recko UZ-303/SmartMedia` (WAV + pattern datoteke).
Banke A/B (interna memorija), postavke zvučne kartice i veličina prozora spremaju se automatski pri izlasku
(Windows: `%APPDATA%\Mr Recko UZ-303`).

**Tvornički sadržaj:** banka A ima sintetizirane bubnjeve i loop, pattern A1 je demo na 90 BPM
(`PATTERN SELECT` → pad 1).

**Snimanje patterna (kao u priručniku, str. 44–46):**

1. `PATTERN SELECT` (svijetli, displej „Ptn”) → `REC` (svijetli, trepću prazni padovi, kreće metronom)
2. pad za pattern (pad svijetli, `REC` trepće); po želji odaberi banku patterna tipkama A–D
3. postavke prije ili tijekom snimanja:
   `START/END/LEVEL` + CTRL 3 = glasnoća metronoma,
   `TIME/BPM` + CTRL 2 = tempo 40–200 (**ulijevo brže, udesno sporije**, kao na originalu),
   `LENGTH` + CTRL 3 = duljina 1–99 taktova, `QUANTIZE` + CTRL 3 = oFF / 4 / 8 / 8-3 / 16
4. `REC` → jedan takt odbrojavanja „-4, -3, -2, -1”, zatim snimanje; displej pokazuje takt.dobu (npr. „2.3”)
5. snimanje se vrti u petlji (overdub); `DEL` → „ErS”: drži pad da obrišeš njegove udarce (točkice trepću)
6. `REC` → točkice trepću dok se pattern sprema

**Zaustavljanje patterna:** `CANCEL` (PATTERN STOP) ili `PATTERN SELECT` → pad patterna koji svira (svijetli).
Utišava se i sve što je pattern pokrenuo (i dugi one-shot sampleovi); ono što sviraš rukom svira dalje.

**MARK (početna / završna točka, str. 39):** pad → `MARK` na mjestu početka → `MARK` na mjestu kraja
(ili `MARK` + pad → `MARK` samo za kraj, odnosno `MARK` → ponovno pad samo za početak).
Točka je mjesto koje se *čulo* u trenutku pritiska (oduzima se latencija zvučne kartice), a uz
**Uređaj → MARK: precizno poravnanje** (uključeno) početak sjeda točno na napad udarca, a kraj točno
ispred sljedećeg udarca (traži se ±60 ms oko pritiska); bez udarca u blizini točka ide na prolaz kroz nulu.
Kraj se poravnava na dobu samo ako tempo postaviš *između* dva pritiska MARK (kao na originalu).
Uz `REVERSE` prvi pritisak postavlja kraj u sampleu (jer se svira unatrag).

**MIDI sinkronizacija (str. 54–55):** drži `TIME/BPM` dok uključuješ POWER, CTRL 1 bira način, `TIME/BPM` potvrđuje:
* **Aut** – tempo prati MIDI clock; MIDI Start/Stop/Continue pokreću i zaustavljaju pattern
  (odaberi ga s `PATTERN SELECT` → drži `REMAIN` + pad; bez odabira svira zadnji pattern)
* **tMp** – samo tempo; pattern pokrećeš padom, zaustavljaš s `CANCEL` (Stop sekvencera ga ne zaustavlja)
* **oFF** – MIDI clock se ignorira

Pattern se fazno drži uz MIDI clock (ne „klizi” ni nakon dugo vremena ni nakon promjene tempa),
a uz upaljen `TIME/BPM` displej pokazuje „---” dok tempo dolazi izvana.

## Izgradnja

Potrebno: CMake ≥ 3.22, C++20 prevoditelj, JUCE 9 (preuzima se automatski).

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
```

```bash
cmake --build build --config Release -j
```

Na Windowsu treba Visual Studio 2022 (ili noviji) s „Desktop development with C++”; naredbe se pokreću u
*Developer PowerShellu*. Aplikacija je u `build/MrReckoUZ303_artefacts/Release/Mr Recko UZ-303.exe`
(C++ runtime je statički povezan, pa .exe radi i na računalu bez Visual Studija).
S lokalnim JUCE-om: `-DJUCE_DIR=/putanja/do/JUCE`. Na Linuxu treba uobičajene JUCE pakete
(`libasound2-dev libx11-dev libxi-dev libxrandr-dev libxinerama-dev libxcursor-dev libfreetype-dev libfontconfig1-dev`).

ASIO: preuzmi Steinbergov ASIO SDK (https://www.steinberg.net/asiosdk) i dodaj
`-DUZ_ASIO_SDK_DIR=C:/putanja/do/ASIOSDK` (mapa u kojoj je `common/iasiodrv.h`). Bez toga aplikacija radi s
WASAPI/DirectSound. ASIO je zaštitni znak tvrtke Steinberg Media Technologies GmbH; SDK se ne nalazi u repozitoriju.

Isti postupak (uključujući preuzimanje ASIO SDK-a) automatski izvodi `.github/workflows/windows.yml` na svakom pushu.

Test enginea bez sučelja (samplanje, svi efekti, sekvencer, MIDI, spremanje stanja, uvoz WAV-a):

```bash
./build/UZ303EngineTest_artefacts/Release/UZ303EngineTest
```

## Kako je nastalo sučelje (Inkscape + Blender)

Sve se generira iz koda, a jedini izvor mjera je `art/layout.py` (koordinate svih tipki, gumba, zaslona u
pikselima panela 772 × 1124; 1 px ≈ 0,22 mm).

1. `art/gen_art.py` napiše SVG tisak (gornja ploča, natpisi tipki, prednja strana kućišta) i rasterizira ga
   **Inkscapeom** u 3× rezoluciji.
2. `art/blender_build.py` (Blender 5 / `bpy`) složi 3D model: aluminijsku ploču s brušenom teksturom,
   gumene tipke i padove s emisijom za LED, potenciometre, zaslon i kućište, te renderira **Cycles**om
   (ortografska kamera nagnuta 16°, OIDN denoiser):
   * `Resources/panel_off.png` – sve ugašeno
   * `Resources/panel_on.png` – sve LED upaljene (aplikacija iz njega izrezuje upaljene tipke)
   * `Resources/knob_strip.png` – 101 sličica potenciometra (−150° … +150°)
   * `Resources/layout.json` – projicirane koordinate tipki iz 3D scene, za klikove

```bash
python3 art/gen_art.py
```

```bash
python3 art/blender_build.py
```

(drugi korak traži Python s modulom `bpy`, npr. `pip install bpy`.)

## Struktura

```
Source/Engine/Device.*        stroj stanja uređaja, glasovi, samplanje, sekvencer, MIDI, kartica
Source/Engine/Effects.*       26 efekata + formatiranje vrijednosti za zaslon
Source/Engine/FactoryContent.* tvornički uzorci i demo pattern
Source/App/Main.cpp           aplikacija i prozor
Source/App/MainComponent.*    zvučna kartica, MIDI (note + clock), izbornik, spremanje stanja
Source/UI/PanelComponent.*    panel: renderi + živi LED-ovi, zaslon, potenciometri
Source/UI/SevenSegment.*      3-znamenkasti crveni LED zaslon
Tests/EngineTest.cpp          headless test
art/                          Inkscape + Blender pipeline
```
