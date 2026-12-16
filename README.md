# Bilancio (Casio fx-CG50 `.g3a` Add-in)

Add-in nativo in C (`gint` / `fxsdk`) per **Casio fx-CG50** con navigazione completa tramite **frecce direzionali** (`SU` / `GIU` / `SX` / `DX`), `EXE` ed `EXIT`.

## Funzionalita' principali
- **Menu scrollabili**: scorri tutte le 11 cartelle e le relative sotto-voci con le frecce `SU`/`GIU` (oppure `SX`/`DX` per saltare di 5 voci, o i tasti `1`..`9` come scorciatoia).
- **Parser matematico integrato**: in ogni campo puoi scrivere somme, sottrazioni, prodotti, divisioni e parentesi (es. `133700+311900`), con anteprima istantanea del risultato prima di premere `EXE`.
- **Annullamento rapido**: premi `EXIT` in qualunque punto per annullare l'inserimento corrente e tornare al menu.

## Come ottenere `Bilancio.g3a`

### Opzione A: Compilazione automatica su GitHub (senza installare nulla sul PC)
1. Crea un nuovo repository su GitHub (anche privato).
2. Carica tutto il contenuto di questa cartella (`CMakeLists.txt`, `src/`, `assets-cg/`, `.github/`).
3. Vai nella scheda **Actions** del repository, apri il workflow **Build Bilancio.g3a** e scarica l'artefatto **Bilancio-g3a** (`Bilancio.g3a`).
4. Collega la Casio fx-CG50 al PC via USB e copia `Bilancio.g3a` nella cartella principale della calcolatrice.

### Opzione B: Compilazione locale con fxSDK
```bash
fxsdk build-cg
```
Il file compilato verra' generato in `build-cg/Bilancio.g3a`.
