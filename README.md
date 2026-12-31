# Silvester 67

Kleine native Windows-App: Countdown bis 2027, um Mitternacht rollt die 6 in 2026 zur 7 und eine riesige 67 füllt den Bildschirm, mit Beat und Feuerwerk aus kleinen 6en und 7en.

Eine einzelne exe (rund 58 KB), geschrieben in C++ mit Win32, Direct2D und DirectWrite.

## Bauen

Benötigt `g++` (MinGW-w64, zum Beispiel WinLibs) im `PATH`:

```bat
.\build.bat
```

## Bedienung

- `silvester67.exe` vor Mitternacht starten. Die App läuft unsichtbar im Hintergrund und erscheint eine Minute vorher von selbst im Vollbild (einstellbar).
- Fenster vorher öffnen: Symbol neben der Uhr anklicken oder die exe noch einmal starten. Rechtsklick auf das Symbol: Beenden.

Im Fenster:

- Pfeil hoch/runter: wie lange vorher der Countdown erscheint, von 10 Sekunden bis 60 Minuten. Die App merkt sich den Wert.
- Leertaste: Vorschau (endet nach 20 Sekunden oder mit Esc)
- T: Test-Uhrzeit eintippen (`HHMM` oder `HHMMSS`), Enter startet. Die Animation läuft dann heute zu dieser Uhrzeit, danach zählt die App wieder bis Mitternacht.
- Esc: zurück in den Hintergrund, einen Test abbrechen, im Vollbild beenden

Die App nutzt die Ortszeit des PCs und hält PC und Bildschirm wach, solange sie läuft.

## Web-Version

`index.html` ist die ursprüngliche Fassung für den Browser. Sie läuft ohne Build, muss aber geöffnet und im Vordergrund bleiben.
