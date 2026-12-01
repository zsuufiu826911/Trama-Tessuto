# Grammatica formale di Trama Tessuto (EBNF)

**Versione:** 0.2.0 — allineata a `02-语言规范.md`.
La grammatica descrive il parser reale (`tessuto/sintassi.py`). `{ x }` = zero o più, `[ x ]` =
opzionale, `( a | b )` = alternativa.

```ebnf
(* ============================================================ lessico *)
lettera          = ? Unicode L* o Nl ? ;
cifra            = "0" | … | "9" ;
IDENTIFICATORE   = ( lettera | "_" ), { lettera | cifra | "_" } ;
INTERO           = cifra, { cifra | "_" } ;
DECIMALE         = cifra, { cifra | "_" }, ",", cifra, { cifra | "_" } ;
REALE            = DECIMALE, ( "e" | "E" ), [ "+" | "-" ], cifra, { cifra } ;
TESTO            = caporali | doppie ;
caporali         = "«", { escape | interpolazione | carattere }, "»" ;
doppie           = '"', { escape | interpolazione | carattere }, '"' ;
interpolazione   = "{", espressione, "}" ;
escape           = "\\", ( '"' | "«" | "»" | "\\" | "n" | "t" | "r" | "0" | "{" | "}" | "u", "{", esa, { esa }, "}" ) ;
INDENTA          = ? aumento del rientro logico ? ;
DEDENTA          = ? diminuzione del rientro logico ? ;
FINE_RIGA        = ? fine della riga logica ? ;
```

Commenti: `# … FINE_RIGA` e `#= … =#`. I commenti non producono token.

## 1. Modulo

```ebnf
modulo           = { importazione | tema | serbatoio | componente | pagina | applicazione }, FINE_FILE ;
importazione     = "usa", [ "contratto" ], ( TESTO | nome_modulo ), [ "come", IDENTIFICATORE | "di", "{", nomi, "}" ], FINE_RIGA ;
nome_modulo      = IDENTIFICATORE, { "/", IDENTIFICATORE } ;
nomi             = nome, { ";", nome } ;
nome             = IDENTIFICATORE | "@", IDENTIFICATORE ;
tema             = "tema", IDENTIFICATORE, FINE_RIGA, INDENTA, { voce_tema }, DEDENTA, [ chiusura ] ;
voce_tema        = nome_attributo, ":", valori_stile, FINE_RIGA ;
serbatoio        = "serbatoio", IDENTIFICATORE, FINE_RIGA, INDENTA,
                   { dichiarazione_filo | dichiarazione_nodo | azione }, DEDENTA, [ chiusura ] ;
```

`chiusura = "chiudi", [ parola, [ IDENTIFICATORE ] ], FINE_RIGA` è ammessa solo dopo le
dichiarazioni di primo livello.

## 2. Componenti e pagine

```ebnf
componente       = "componente", IDENTIFICATORE, FINE_RIGA, INDENTA, { voce_componente }, DEDENTA, [ chiusura ] ;
pagina           = "pagina", IDENTIFICATORE, FINE_RIGA, INDENTA, { voce_componente }, DEDENTA, [ chiusura ] ;
voce_componente  = firma_proprieta | dichiarazione_filo | dichiarazione_nodo | azione
                 | dichiarazione_evento | nascita | morte | stile | tessuto ;
firma_proprieta  = "fili", parametri, FINE_RIGA ;
parametri        = parametro, { ";", parametro } ;
parametro        = IDENTIFICATORE, [ ":", tipo ], [ "=", espressione ] ;
dichiarazione_filo = "filo", IDENTIFICATORE, [ ":", [ tipo ], ( "=" | ":" ), espressione ]
                   | "filo", IDENTIFICATORE, ":", tipo, [ "=", espressione ], [ "fisso" ], FINE_RIGA ;
dichiarazione_nodo = "nodo", IDENTIFICATORE, [ ":", tipo ], FINE_RIGA,
                     INDENTA, "intreccia", espressione, FINE_RIGA, DEDENTA ;
azione           = "azione", IDENTIFICATORE, FINE_RIGA, INDENTA, { istruzione }, DEDENTA ;
dichiarazione_evento = "evento", IDENTIFICATORE, [ ":", tipo ], FINE_RIGA ;
nascita          = "nascita", FINE_RIGA, INDENTA, { istruzione }, DEDENTA ;
morte            = "morte", FINE_RIGA, INDENTA, { istruzione }, DEDENTA ;
```

## 3. Tipi

```ebnf
tipo             = IDENTIFICATORE, [ "(", tipo, { ";", tipo }, ")" ], [ "?" ] ;
```

## 4. Istruzioni

```ebnf
istruzione       = aggiorna | locale | se | per | ripeti | mentre | scegli | prova
                 | lancia | emetti | naviga | restituisci | ferma | continua
                 | "esegui", espressione, FINE_RIGA | espressione, FINE_RIGA ;
aggiorna         = "aggiorna", espressione, ( "con" | "=" ), espressione, FINE_RIGA ;
locale           = "filo", IDENTIFICATORE, [ ":", tipo ], "=", espressione, [ "fisso" ], FINE_RIGA ;
se               = "se", espressione, FINE_RIGA, INDENTA, { istruzione }, DEDENTA,
                   [ "altrimenti", ( FINE_RIGA, INDENTA, { istruzione }, DEDENTA
                                   | "se", espressione, FINE_RIGA, INDENTA, { istruzione }, DEDENTA ) ] ;
per              = "per", IDENTIFICATORE, "in", espressione, FINE_RIGA, INDENTA, { istruzione }, DEDENTA ;
ripeti           = "ripeti", espressione, "volte", FINE_RIGA, INDENTA, { istruzione }, DEDENTA ;
mentre           = "mentre", espressione, FINE_RIGA, INDENTA, { istruzione }, DEDENTA ;
scegli           = "scegli", espressione, FINE_RIGA, INDENTA,
                   { "caso", espressione, { ";", espressione }, FINE_RIGA, INDENTA, { istruzione }, DEDENTA
                   | "altrimenti", FINE_RIGA, INDENTA, { istruzione }, DEDENTA }, DEDENTA ;
prova            = "prova", FINE_RIGA, INDENTA, { istruzione }, DEDENTA,
                   [ "riprendi", [ IDENTIFICATORE ], FINE_RIGA, INDENTA, { istruzione }, DEDENTA ],
                   [ "finalmente", FINE_RIGA, INDENTA, { istruzione }, DEDENTA ] ;
lancia           = "lancia", espressione, FINE_RIGA ;
emetti           = "emetti", IDENTIFICATORE, [ "con", espressione ], FINE_RIGA ;
naviga           = "naviga", espressione, FINE_RIGA ;
restituisci      = "restituisci", [ espressione ], FINE_RIGA ;
ferma            = "ferma", FINE_RIGA ;
continua         = "continua", FINE_RIGA ;
```

## 5. Tessuto (interfaccia)

```ebnf
tessuto          = "tessuto", FINE_RIGA, INDENTA, { voce_ui }, DEDENTA ;
voce_ui          = elemento | se_ui | per_ui | scegli_ui | incavo | dinamico ;
elemento         = nome_elemento, [ attributi ], FINE_RIGA, [ INDENTA, { voce_ui }, DEDENTA ] ;
nome_elemento    = nome, { ".", nome } ;
attributi        = attributo, { [ ";" ], attributo } ;
attributo        = nome_attributo, ":", espressione ;
se_ui            = "se", espressione, FINE_RIGA, INDENTA, { voce_ui }, DEDENTA,
                   [ "altrimenti", ( FINE_RIGA, INDENTA, { voce_ui }, DEDENTA
                                   | "se", espressione, FINE_RIGA, INDENTA, { voce_ui }, DEDENTA ) ] ;
per_ui           = "per", IDENTIFICATORE, "in", espressione, [ "chiave", ":", espressione ],
                   FINE_RIGA, INDENTA, { voce_ui }, DEDENTA,
                   [ "vuoto", FINE_RIGA, INDENTA, { voce_ui }, DEDENTA ] ;
scegli_ui        = "scegli", espressione, FINE_RIGA, INDENTA,
                   { "caso", espressione, { ";", espressione }, FINE_RIGA, INDENTA, { voce_ui }, DEDENTA
                   | "altrimenti", FINE_RIGA, INDENTA, { voce_ui }, DEDENTA }, DEDENTA ;
incavo           = "incavo", [ "nome", ":", espressione ], FINE_RIGA,
                   [ INDENTA, { voce_ui }, DEDENTA ] ;
dinamico         = "dinamico", attributo, { [ ";" ], attributo }, FINE_RIGA ;
```

Un elemento con solo un testo dopo il nome (`testo «ciao»`) equivale a `testo contenuto: «ciao»`.

## 6. Stile

```ebnf
stile            = "stile", FINE_RIGA, INDENTA, { voce_stile }, DEDENTA ;
voce_stile       = variabile | animazione | media | regola ;
variabile        = "variabile", IDENTIFICATORE, ":", valori_stile, FINE_RIGA ;
animazione       = "animazione", IDENTIFICATORE, FINE_RIGA, INDENTA,
                   { fotogramma }, DEDENTA ;
fotogramma       = ( "da" | "a" | "inizio" | "fine" | PERCENTUALE ), FINE_RIGA,
                   INDENTA, { dichiarazione_stile }, DEDENTA ;
media            = "quando", ( "larghezza" | "altezza" ), ( "<" | "<=" | ">" | ">=" | "=" ), numero,
                   FINE_RIGA, INDENTA, { regola }, DEDENTA ;
regola           = selettore, FINE_RIGA, INDENTA, { dichiarazione_stile | stato }, DEDENTA ;
selettore        = ? radice | .classe | primitivo | combinazioni con ">" e spazi ? ;
stato            = "quando", ( "sopravvolto" | "fuoco" | "premuto" | "disabilitato"
                   | "selezionato" | "errore" | "primo" | "ultimo" ),
                   FINE_RIGA, INDENTA, { dichiarazione_stile }, DEDENTA ;
dichiarazione_stile = nome_attributo, ":", valori_stile, FINE_RIGA ;
valori_stile     = valore, { valore } ;
valore           = TESTO | numero | "@", IDENTIFICATORE | parola | "%" | "-" | "." ;
```

## 7. Espressioni

Precedenza dal basso all'alto: `o` (1), `e` (3), confronti (4), `+ - − ·` (5) con `??`
associativo a destra alla stessa precedenza, `* × / ÷ // %` (6), `^` (7, a destra), unari
`non - +`, accesso `.` `?.` `[]` e chiamata `()`.

```ebnf
espressione      = espressione_binaria | primaria ;
primaria         = NUMERO | TESTO | "vero" | "falso" | "nullo" | nome | "(" … ")" | "[" … "]"
                 | "{" … "}" | "se", espressione, "allora", espressione, "altrimenti", espressione
                 | "con", parametri_lambda, "→", espressione ;
parametri_lambda = IDENTIFICATORE, { ";", IDENTIFICATORE } ;
```

`(a: 1; b: 2)` è un record; `()` è la mappa vuota; `{}` è la mappa vuota. Gli argomenti delle
chiamate e le liste usano `;` come separatore (la virgola è decimale).
