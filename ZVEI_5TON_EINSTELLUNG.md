# ZVEI 5-Ton-Folgen einstellen

Es können bis zu **16 Folgen** gespeichert werden. Jede Folge hat:

| Feld | Beschreibung |
|------|--------------|
| Name | bis zu 14 Zeichen (Großbuchstaben, Ziffern, Leerzeichen und gängige Satzzeichen; Kleinbuchstaben aus CHIRP werden zu Großbuchstaben), wird im Alarmfenster angezeigt |
| Code | 5 Zeichen: Ziffern `0`–`9`, `R` (Wiederholton) |
| Alarmtyp | 440 Hz oder 880 Hz (Piepton, 0,5 s an, 0,5 s aus), Woop, Wail oder **None** (stumm, nur Blinken) |
| Zeit | maximale Alarmdauer: 5, 10, 15, 30, 45 oder 60 s |
| Aktiv | Folge ein-/ausschalten |

## Einstellen am Gerät

1. **MENU** lang drücken. Das Menü öffnet ohne PIN (Alarm Delay, Display time, Battery, Pager volume). Alles Weitere steht unter **5 – Admin settings**, das die Admin-PIN abfragt (Standard `1234`, falls aktiviert). Die folgenden Nummern beziehen sich auf das Admin-Menü, außer bei Alarm Delay.
2. Im Admin-Menü **2 – Sequences** wählen. Mit **UP/DOWN** eine Zeile wählen, **MENU** öffnet den Editor.
   Die Liste zeigt `NN*CODE NAME`, `*` bedeutet aktiv.
3. Im Editor mit **UP/DOWN** das Feld wählen, mit **MENU** bearbeiten:
   - **Name:** Multi-Tap über die Zifferntasten (z. B. `2` = A, B, C, 2), **UP/DOWN** bewegt den Cursor, `*` löscht, **MENU** speichert, **EXIT** verwirft.
   - **Code:** fünf Zeichen eingeben, `*` steht für `R`, **DOWN** löscht das letzte Zeichen. Doppelte Ziffern gibst du einfach so ein (`30112`): Wie beim Sender erwartet die Firmware die zweite von zwei gleichen Ziffern als Wiederholungston R (gesendet wird `301R2`). Beispiel-WAV: `test\5-Ton-Folge_30112.wav`.
   - **Alarm:** **UP/DOWN** wechselt den Typ und spielt ihn zur Probe ab, **MENU** spielt erneut ab.
   - **Time:** **UP** länger, **DOWN** kürzer.
   - **Active:** schaltet die Folge ein oder aus (nur mit vollständigem Code).
4. Menüpunkt **1 – Alarm Delay** (mit **UP/DOWN** umschalten): *Squelch closed* = lauter Alarm, sobald die Rauschsperre mindestens 1 s geschlossen ist, also niemand auf dem Kanal spricht (Standard; nur mit Squelch-Stufe > 0, spätestens nach 60 s, damit der Alarm bei dauerbelegtem Kanal nicht ausbleibt). *After 7s quiet* = lauter Alarm nach 7 s ohne weitere Folge.
5. **EXIT** geht jeweils eine Ebene zurück. Änderungen werden sofort im EEPROM gespeichert.

## Verhalten bei einem Alarm

- Das Alarmfenster listet die Namen aller erkannten Folgen zeilenweise auf (neueste unten). Hat eine Folge keinen Namen, wird ihr Code angezeigt.
- Solange der Alarm läuft (maximal die eingestellte Dauer), blinkt der Bildschirm.
- Typ **None** ist stumm, blinkt aber für die eingestellte Dauer.
- Ein stummer Alarm unterbricht nie einen lauten. Folgt ein lauter Alarm auf einen stummen, spielt er sofort.
- EXIT oder PTT beenden Ton und Blinken, das Alarmfenster bleibt. Geschlossen wird es nur mit EXIT (ein zweiter Druck, bzw. der erste, wenn der Alarm vollständig abgelaufen ist). Der BK4819 kann nicht gleichzeitig einen Ton ausgeben und empfangen. Deshalb startet ein lauter Alarm erst, wenn 7 Sekunden lang keine weitere passende 5-Ton-Folge erkannt wurde (jede neue Folge startet die 7 Sekunden neu, z. B. bei einem Sirenensignal zwischen zwei Folgen). Bildschirm und Blinken beginnen sofort, die eingestellte Alarmdauer zählt ab Tonbeginn. Stumme Alarme (None) sind davon nicht betroffen. Ein lang laufender Ton pausiert deshalb alle 6 s für ein 1,5 s langes Hörfenster (`ALARM_LISTEN_*` in `src/alarm.h`), damit weitere Folgen nicht verpasst werden. Im Hörfenster ist der Kanal hörbar.
- Ab dem ersten Alarm wird der Funkkanal wiedergegeben (solange kein Alarmton läuft) und bleibt nach dem letzten Alarm noch 5 Minuten offen. Das ist standardmäßig aktiv (`enable_post_alarm_rx`).
- Mit AUF/AB blätterst du durch die Alarmliste: aktuelle Alarme (neueste zuerst, nummeriert, z. B. „01. Code-1"), eine Trennlinie, darunter die letzten 16 geschlossenen Alarme. Eine weitere Trennlinie steht bei mehr als 15 Minuten Abstand zwischen zwei Alarmen. Kurzes Drücken der **MENU**-Taste im Startbildschirm öffnet diese Historie erneut. Oben rechts steht das Alter des obersten Eintrags („12m ago“). Die letzten 16 Alarme liegen zusätzlich im EEPROM (0x1BD0–0x1BFF) und sind nach dem Einschalten wieder da, allerdings ohne Zeitangabe („earlier“) und ohne Ton. Nicht quittierte Alarme erscheinen erneut auf dem Alarmfenster. Ein CHIRP-Upload überschreibt diesen Speicher mit dem Stand seines Abbilds. Ein stummgeschalteter, nicht quittierter Alarm lässt die rote LED alle 2 s kurz aufblitzen, bis EXIT ihn schließt. Wurden mehrere Folgen erkannt, spielt der Alarmtyp mit der höchsten Priorität (niedrig → hoch: None, 440 Hz, 880 Hz, Woop, Wail).
- Admin-Punkt **5 – Lock channel** (Standard: an): Ist er an, ist der Kanal fest, weder **UP/DOWN** noch die Zifferntasten wechseln ihn im Startbildschirm. Ist er aus, geht beides.
- Admin-Punkt **3 – Channels**: Kanal wählen sowie am Gerät anlegen, ändern und löschen. Mit UP/DOWN oder Nummer den Speicherplatz wählen, **\*** übernimmt ihn als aktiven Kanal (`*` hinter dem Namen), MENU öffnet die Felder: Name, Frequenz, FM/AM, Bandbreite, Sendeablage (Simplex, Plus, Minus, kein Senden) mit Offset, Leistung und CTCSS-Ton. EXIT speichert und geht zurück. Löschen steht als letztes Feld.
- Admin-Punkt **6 – Mode switching** (Standard: erlaubt): Ist er auf *Not allowed*, schaltet **\*** kurz den Modus nicht mehr um, und der Modus wird im Startbildschirm nicht angezeigt.
- Admin-Punkt **7 – RX power save** (Standard: aus, *experimentell, am Gerät nicht getestet*): Im Pager-Mode schläft der BK4819 bei dunklem Display 200 ms und hört dann 80 ms. Ein Träger über -97 dBm hält ihn wach, bis er 2 s lang weg war. Beginnt eine Sendung in einer Schlafphase, gehen höchstens die ersten ca. 250 ms verloren. Die meist doppelt gesendete Kennung kommt trotzdem an, eine nur einmal gesendete Folge, die sofort mit den Tönen beginnt, kann aber verpasst werden. Vor dem Einsatz mit der eigenen Alarmierung testen.

## Betriebsmodus umschalten und Einstellungsmenü

- Ein kurzer Druck auf **\*** im Startbildschirm schaltet der Reihe nach zwischen *Pager-Mode*, *Pager+Radio* und *Radio-Mode* um (wird gespeichert). Der aktuelle Modus steht immer in der vorletzten Zeile des Startbildschirms. Mit den Zifferntasten gibst du eine Kanalnummer ein (1–200, wird nach der dritten Ziffer oder kurzer Pause übernommen, EXIT bricht ab), die Kanalnummer steht oben rechts. Der Squelch-Pegel (`SQn`) steht links oben hinter der Modulation und erscheint zusätzlich kurz als `SQUELCH n`, wenn du ihn mit den Seitentasten änderst.
- Das Einstellungsmenü (MENU lang) ist eine scrollbare Liste: **UP/DOWN** wählt den Punkt (dunkel hinterlegt), **MENU** öffnet ihn, oder du drückst direkt die Nummer des Punkts.

## Tastensperre und Sendemodus

- **Tastensperre:** **F** (die Taste `#`) lang drücken sperrt alle Tasten einschließlich PTT (`LOCK` im Startbildschirm), erneut lang drücken hebt die Sperre auf. Bei gesperrten Tasten können EXIT und PTT einen laufenden Alarm trotzdem stummschalten (den Alarmbildschirm schließen sie nicht).
- **UKW-Radio:** Ein kurzer Druck auf **F** im Startbildschirm öffnet das UKW-Radio (BK1080, 87,5–108 MHz), kurzes **F** schließt es wieder (**EXIT** bricht nur eine Eingabe ab oder schließt die Liste, langes **F** sperrt weiterhin die Tasten). Frequenz per Zifferntasten (`899` = 89,9 MHz, `1017` = 101,7 MHz), UP/DOWN in 100-kHz-Schritten (gehalten = schnell), **\*** startet den Suchlauf in Richtung der zuletzt gedrückten UP/DOWN-Taste (unten angezeigt). **MENU** lang gehalten speichert oder löscht die Frequenz (ein gespeicherter Sender zeigt seine Nummer `Mxx` oben rechts; 20 Plätze, wie in der Original-Firmware ab EEPROM 0x0E40). **MENU** kurz öffnet die Senderliste: UP/DOWN wählen und stellen ein (UP = eine Zeile nach oben), MENU lang löscht den markierten Sender, MENU oder EXIT schließen die Liste, F schließt das Radio. Der Pager hört auf seinem Kanal weiter: Ein Alarm beendet das Radio und läuft wie gewohnt. PTT und Senden sind aus, solange das Radio spielt, der RX-Sparmodus pausiert. Am Gerät nicht getestet.
- **Sendemodus:** Die Firmware empfängt nur, solange der Sendemodus aus ist. **\*** lang gedrückt halten und dabei **PTT** drücken, dann die Sende-PIN eingeben (Standard `0000`, ändern mit Admin-Punkt **8 – TX PIN**). Im Startbildschirm steht dann `TX-ON`, und PTT sendet, solange sie gehalten wird (statt den Monitor zu öffnen). Dieselbe Tastenfolge schaltet den Sendemodus wieder aus. Er wird nie gespeichert und ist nach jedem Neustart aus. Beim Einschalten wechselt der Pager-Modus von Standard auf Listening (ebenfalls nicht gespeichert).
- Gesendet wird FM mit den Sendeeinstellungen des CHIRP-Speicherplatzes: Frequenz plus/minus Ablage (CHIRP „Duplex“), CTCSS-Ton, Leistung Low/Mid/High und Bandbreite. Die Endstufe wird mit der Werkskalibrierung eingestellt (ohne Kalibrierung wird nicht gesendet), höchstens 60 s am Stück. Erlaubt sind nur 136–174 MHz und 400–470 MHz. DCS-Töne, umgekehrte Frequenzen und AM-Kanäle werden nicht gesendet, dann erscheint eine Meldung. Ein laufender Alarmton blockiert das Senden (PTT schaltet erst den Alarm stumm).
- **Am Gerät nicht getestet.** Die Registerfolgen entsprechen der Original-Firmware, ausprobieren konnte ich sie nicht. Sendeleistung und -signal mit geeignetem Messgerät prüfen, und nur dort senden, wo es erlaubt ist.

## Standardwerte

Folge 1: Code `30108`, Name `ALARM`, Woop, 30 s, aktiv. Alle anderen Folgen sind leer.
Beim Update von älteren Firmwareständen (Layout v1) werden Codes, Alarmtypen, Dauer, PIN und Modus automatisch übernommen.

## Hinweis zur Erkennung

Die Töne einer Folge müssen in einem Raster ankommen: Zwei verschiedene Symbole brauchen mindestens 30 ms Abstand (sonst gilt das zweite als Übergangsstörung), höchstens 150 ms (sonst beginnt eine neue Folge) und alle fünf zusammen höchstens 450 ms (Sollwert bei 70 ms je Ton: 280 ms). Die Werte stehen in `src/zvei.h` (`ZVEI_*_TICKS`).

Die Symbole der BK4819 sind nach Frequenz sortiert (Index 0 = 1060 Hz … 10 = 2600 Hz). Die ungenutzten Slots 11–15 werden auf ca. 0 Hz geparkt. Mit den Chip-Standardwerten (Slot 12 ≈ 2411 Hz) konkurrierten sie mit Slot 9 und der Chip verwarf die Ziffer `0` (2400 Hz) komplett.

Das Signal muss ausreichend moduliert sein (Hub). Bei schwachen Testsignalen, z. B. aus SDRangel, den Gain des NFM-Modulators erhöhen. Die Empfindlichkeit der Erkennung wird über die BK4819-Register REG_24 (`0x8C2E`) und REG_48 (`0xB3AF`) festgelegt. Mit `k5 --port COMx console` und `r 24` bzw. `r 48` lassen sich die aktuellen Werte auslesen.

## Testdateien erzeugen und prüfen

```
python tools/zvei_wav_gen.py 30108 test/5-Ton-Folge_30108.wav --amplitude 0.083
python tools/zvei_wav_check.py test/5-Ton-Folge_30108.wav
```

Das erste Skript erzeugt eine WAV-Datei (70 ms je Ton, zweimal hintereinander) zum Abspielen über SDRangel, das zweite zeigt die enthaltenen Töne mit Frequenz und Pegel. `--amplitude 0.083` entspricht dem Pegel von `test/5-Ton-Folge_12345.wav`. Ein direkt aufeinanderfolgend wiederholter Wert muss als `R` geschrieben werden.

## Quelldateien

| Datei | Inhalt |
|-------|--------|
| `src/settings_pager.c/.h` | Speicherlayout, Zugriffsfunktionen, Migration |
| `src/menu_pager.c` | Admin-Menü und Folgen-Editor |
| `src/alarm.c` | Alarm-Engine (Töne, Dauer, Blinken) |
| `src/app.c` | Erkennung, Alarmfenster |
