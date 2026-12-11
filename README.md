# Dia Remastered

![logo](logo.png)

Eine überarbeitete Ausgabe des Diagramm-Editors **Dia**: gleiche Oberfläche,
gleiche Knöpfe am gleichen Platz, aber ohne die bekannten Ärgernisse und
deutlich flüssiger. Gedacht für alle, die seit Jahren mit Dia 0.97.2 arbeiten
(z. B. für Netzwerkpläne) und nichts neu lernen wollen.

*An English summary is at the [end of this page](#english).*

## Download (Windows 10/11, 64 Bit)

- **Installationsprogramm** `Dia-Remastered-…-setup-x64.exe`: installiert ohne
  Administratorrechte (für alle Benutzer auf Wunsch), Deutsch und Englisch,
  verknüpft auf Wunsch `.dia`-Dateien und legt ein Desktop-Symbol an.
- **Portable Version**: ZIP entpacken und `bin\dia.exe` starten, nichts wird
  installiert.

Beides gibt es unter [Releases](https://github.com/arianshah-dev/DIA_Remastered/releases).
Jeder Stand des Codes wird außerdem automatisch gebaut: unter
[Actions](https://github.com/arianshah-dev/DIA_Remastered/actions/workflows/build.yml)
den neuesten grünen Lauf öffnen, unten liegen die Dateien als „Artifacts"
(dafür muss man bei GitHub angemeldet sein).

Dia Remastered lässt sich neben einem alten Dia 0.97.2 installieren. Beide
benutzen dieselben Einstellungen und eigenen Objektbögen in
`%USERPROFILE%\.dia`, Diagramme lassen sich in beiden Versionen öffnen.

## Was ist anders als in Dia 0.97.2?

### Bedienung

- **Touchpad und Mausrad**: Die Scrollweite hängt nicht mehr vom Zoom ab.
  Vorher sprang das Bild bei 800 % achtmal so weit wie bei 100 %, man „flog"
  aus dem Bild. Jetzt wird wie in anderen Programmen in Bildschirm-Pixeln
  gescrollt, auch in kleinen Schritten. Umschalt+Mausrad scrollt waagrecht.
- **Zoomen**: Strg+Mausrad und die Zwei-Finger-Geste auf dem Touchpad zoomen
  gleichmäßig statt sprunghaft. Ein Precision-Touchpad unter Windows zoomte
  vorher bei jeder kleinen Bewegung um eine volle Stufe.
- Scroll- und Zoomgeschwindigkeit sind einstellbar: *Datei → Einstellungen →
  Benutzeroberfläche*.
- **Flüssiges Verschieben** großer Diagramme: Beim Scrollen werden nur die
  neu sichtbaren Streifen gezeichnet. Bei einem Netzwerkplan mit 1180 Objekten
  sinkt die Zeit pro Scroll-Schritt von etwa 14 ms auf etwa 1,5 ms.
- **Klassischer Modus**: Wer den Werkzeugkasten und jedes Diagramm wie in Dia
  0.97 in eigenen Fenstern haben möchte, schaltet das unter *Datei →
  Einstellungen → Benutzeroberfläche → Klassischer Modus* ein. Ohne diesen
  Schalter öffnen sich Diagramme als Reiter in einem Fenster, mit dem
  Werkzeugkasten links.

### Symbole und Linien

- **Linienstärke wächst und schrumpft mit dem Symbol**: Verkleinerte
  Netzwerk- und Cisco-Symbole werden nicht mehr zu schwarzen Klecksen. Die
  Eigenschaft heißt *Linienbreite mit Größe skalieren* und ist bei Symbolen
  eingeschaltet, bei Kästen mit Text aus. Sie wird im Diagramm gespeichert,
  andere Dia-Versionen ignorieren sie.
- Einige Linien in den mitgelieferten Symbolen wurden zehnmal zu dick
  gezeichnet. Das ist behoben.

### Export

- PNG, JPEG und die anderen Bildformate fragen wieder nach der **Bildgröße**
  (Breite, Höhe oder DPI), wie Dia 0.97 bei PNG. Pläne für Dokumente werden
  dadurch scharf. Die zuletzt gewählte Auflösung bleibt erhalten.
- Der Export-Dialog schlägt das zuletzt benutzte Format vor.
- **Diagramm in Word, PowerPoint & Co. einfügen** (Windows): *Bearbeiten →
  Diagramm kopieren* legt das ganze Diagramm als Vektorgrafik (EMF) in die
  Zwischenablage. Das eingefügte Bild hat die Größe des Diagramms, egal
  welcher Bildschirm und welche Windows-Skalierung (125 %, 150 %). Vorher
  hing die Größe vom Bildschirm ab, und große Diagramme wurden abgeschnitten.
  Dasselbe gilt für den Export nach EMF und WMF.
- Abstürze beim Export nach MetaPost, HPGL und CGM sind behoben, ebenso
  Fehlermeldungen bei WPG und DXF.

### Fehler, die einfach weg sind

- Das Hauptfenster startet in sinnvoller Größe statt winzig, und ein
  maximiertes Fenster bleibt maximiert.
- Der Werkzeugkasten zeigt die Werkzeuge in jeder Sprache in vier Spalten. Die
  Objektbogen-Auswahl war in übersetzten Versionen beim ersten Start leer.
- Einige Einstellungen wurden nie gespeichert (Hilfslinien anzeigen,
  durchgezogene Seitenumbrüche, manueller Gitterabstand).
- Die Zoom-Anzeige zeigt nach einer Eingabe „150%" statt „150.000000%".
- Windows: Dateinamen mit Zeichen außerhalb der Windows-Codepage (z. B.
  polnische oder kyrillische Buchstaben) lassen sich per Doppelklick öffnen
  und als PNG, PDF oder SVG exportieren. Ausgaben von `dia.exe` auf der
  Kommandozeile (`--version`, `--list-filters`, Exportmeldungen) erscheinen
  in der Eingabeaufforderung und in PowerShell und kommen in Skripten und
  Umleitungen an, und `dia -t png -O Ordner …` schreibt in den angegebenen
  Ordner.
- Windows: Stürzt Dia ab, verschwindet das Fenster nicht mehr kommentarlos.
  Eine Meldung nennt den Fehler und die Logdatei mit den Einzelheiten. Den
  Text der Meldung kann man markieren und kopieren. Fehlt ein Teil von Dia
  (etwa weil ein Virenscanner ein Plug-in blockiert), sagt Dia das beim
  Start, statt sich still zu beenden.
- Windows: Dia verschwand nach dem Startbild wieder, sobald im Ordner `.dia`
  die Datei `pluginrc` lag, also ab dem zweiten Start und mit den
  Einstellungen von Dia 0.97 sofort. Das XSLT-Plug-in gab beim Laden Daten
  frei, die Dia danach noch brauchte.
- Eigene Kopien mitgelieferter Objektbögen (etwa ein mit Dia 0.97 um eigene
  Objekte erweiterter Bogen „Netzwerk") lösen keinen Hinweis und keinen
  zusätzlichen Bogen „… [Copy of system]" mehr aus, nur weil die Datei des
  mitgelieferten Bogens neuer ist. Dia meldet sich nur noch, wenn der
  mitgelieferte Bogen wirklich Objekte enthält, die in der eigenen Kopie
  fehlen.
- Das Handbuch ist dabei: *Hilfe → Hilfe* (F1) öffnet es auf Deutsch (oder
  Englisch, Französisch, Baskisch, je nach Sprache von Windows), auch wenn
  der Windows-Benutzername Umlaute enthält.
- Die Entwickler-Menüs „Debug" und „Test" einiger Plug-ins sind ausgeblendet.
  Wer sie braucht, setzt die Umgebungsvariable `DIA_DEBUG_MENU=1`.
- Die deutsche Übersetzung ist vollständig.

Technische Einzelheiten zu jeder Änderung stehen in der
[Commit-Historie](https://github.com/arianshah-dev/DIA_Remastered/commits/).

## Hinweise

- Die Windows-Version enthält das Python-Plug-in nicht, dafür müsste eine
  komplette Python-Umgebung mitgeliefert werden. Alle anderen Import- und
  Exportformate sind dabei.
- Fehler bitte unter
  [Issues](https://github.com/arianshah-dev/DIA_Remastered/issues) melden,
  **nicht** beim GNOME-Projekt. Dort ist diese Ausgabe unbekannt.
- Unter Windows schreibt Dia bei jedem Start die Datei
  `%TEMP%\dia-remastered.log` mit Warnungen, dem Text jeder Meldung, die
  Dia angezeigt hat, und, nach einem Absturz, der Stelle, an der es
  passiert ist. Die Datei vom Start davor heißt
  `dia-remastered-previous.log`. Bitte legen Sie sie einem Fehlerbericht
  bei (im Explorer `%TEMP%` in die Adresszeile eingeben). Der eigene
  Benutzerordner steht darin als `%USERPROFILE%`, ohne Benutzernamen.

## Selbst bauen

Linux (Debian/Ubuntu: Pakete wie in
[.github/workflows/build.yml](.github/workflows/build.yml)). Dia braucht
libxml2 ab Version 2.14:

```sh
meson setup build
ninja -C build
meson test -C build
sudo ninja -C build install
```

Windows mit [MSYS2](https://www.msys2.org) (Konsole „UCRT64"). Die nötigen
Pakete stehen im Workflow:

```sh
meson setup _build --buildtype=release --prefix="$(cygpath -m "$PWD/_install")" -Ddoc=disabled -Dtests=false -Dpython=disabled
ninja -C _build && meson install -C _build
build-aux/windows/bundle.sh _install dist/Dia          # portabler Ordner
"/c/Program Files (x86)/Inno Setup 6/ISCC.exe" build-aux/windows/dia.iss   # Installationsprogramm
```

Eine neue Version mit Installationsprogramm und ZIP veröffentlicht GitHub
Actions selbst, sobald ein Tag `v…` gepusht wird, z. B. `v0.98.0-r1`.

Weitere Hinweise zum Bauen stehen in [BUILDING.md](BUILDING.md).

## Herkunft und Lizenz

Dia Remastered ist ein inoffizieller Fork von
[GNOME Dia](https://gitlab.gnome.org/GNOME/dia) (Entwicklungsstand 0.98,
GTK 3). Dia stammt von Alexander Larsson und wurde von Hans Breuer, Zander
Brown, Lars R. Clausen, Cyrille Chépélov, James Henstridge, Steffen Macke
(dia-installer.de) und vielen anderen weiterentwickelt, siehe *Hilfe → Info*.
Wie Dia steht diese Ausgabe
unter der GNU General Public License, Version 2 oder später
([COPYING](COPYING)).

Die Änderungen dieser Ausgabe wurden mithilfe von KI-Werkzeugen erstellt.
Das Dia-Projekt nimmt laut seiner [README](README.upstream.md) keine
KI-generierten Beiträge an. Diese Änderungen sind deshalb nicht dafür gedacht,
beim Original-Projekt eingereicht zu werden.

---

## English

**Dia Remastered** is an unofficial fork of the GNOME diagram editor Dia
(0.98 development version, GTK 3). The user interface and the position of
every button stay as people know them from Dia 0.97. What changes:

- touchpad and wheel scrolling no longer depend on the zoom level, so you no
  longer fly off the view; zooming is proportional, pinch-to-zoom works
- scrolling large diagrams reuses the rendered pixels: about 10× faster per
  step on a plan with 1180 objects
- line widths of icons (network and Cisco shapes, …) scale with their size
- bitmap export asks for the image size again; several export crashes fixed
- Windows: "Copy Diagram" puts the diagram on the clipboard for Word,
  PowerPoint and others, at the diagram's size on every screen and scaling;
  the same goes for EMF and WMF export
- a "Classic Mode" preference brings back separate toolbox and diagram
  windows as in Dia 0.97
- a complete German translation, the manual (F1), a Windows installer and
  a portable build

Downloads are on the [Releases](https://github.com/arianshah-dev/DIA_Remastered/releases)
page and as artifacts of every [CI run](https://github.com/arianshah-dev/DIA_Remastered/actions/workflows/build.yml).
Please report problems [here](https://github.com/arianshah-dev/DIA_Remastered/issues),
not to the GNOME project.

The changes in this fork were made with the help of AI tools. Upstream Dia
does not accept AI-generated contributions (see
[README.upstream.md](README.upstream.md)), so these changes are not meant to
be submitted there. Dia is licensed under the GPL, version 2 or later
([COPYING](COPYING)); all credit for Dia itself goes to its authors.
