# Grammatica formale di Trama (EBNF)

**Versione:** 0.1.0 — allineata a `03-语言规范.md` 0.1.0
**Notazione:** EBNF classica. `{ x }` = zero o più; `[ x ]` = opzionale; `( a | b )` =
alternativa; `"x"` = terminale letterale; `(* … *)` = commento. I terminali il cui nome è in
MAIUSCOLO sono prodotti dal lexer e definiti nella sezione 1.

---

## 1. Terminali del lexer

```ebnf
IDENTIFICATORE   = ( lettera | "_" ), { lettera | cifra | "_" } ;
lettera          = ? Unicode L* o Nl ? ;
cifra            = "0" | "1" | … | "9" ;

INTERO           = cifra, { cifra | "_" }, [ cifra ] ;
DECIMALE         = cifra, { cifra | "_" }, ",", cifra, { cifra | "_" } ;
REALE            = DECIMALE, ( "e" | "E" ), [ "+" | "-" ], cifra, { cifra } ;
TESTO            = testo_caporali | testo_doppie ;
testo_caporali   = "«", { carattere_testo | escape | interpolazione }, "»" ;
testo_ddoppie    = '"',  { carattere_testo | escape | interpolazione }, '"'  ;
escape           = "\\", ( '"' | "«" | "»" | "\\" | "n" | "t" | "r" | "0"
                          | "{" | "}" | ( "u", "{", esa, { esa }, "}" ) ) ;
esa              = cifra | "a"…"f" | "A"…"F" ;
interpolazione   = "{", espressione, "}" ;

INDENTAZIONE     = ? aumento del rientro logico ? ;
DEDENTAZIONE     = ? diminuzione del rientro logico ? ;
FINE_RIGA        = ? fine di una riga logica ? ;
FINE_FILE        = ? fine del sorgente ? ;
```

I commenti (`# …`, `#= … =#`) sono scartati dal lexer e non producono terminali.

Simboli (terminali letterali del parser):

```ebnf
":", ";", ",", ".", "(", ")", "[", "]", "{", "}", "|", "&", "@",
"+", "-", "−", "·", "*", "×", "/", "÷", "^", "%", "..", "..=",
"=", "==", "≠", "!=", "<>", "<", "<=", "≤", ">", ">=", "≥", "→", "?", "?.", "??",
```

e le **49 parole riservate** elencate nella specifica (art. 3.3), ciascuna con un proprio
terminale:

```
azione aggiorna altrimenti annoda applica attendi campo caso chiudi come con
continua di e entro esegui esporta falso ferma fili filo finalmente fisso in
intreccia lancia mentre mostra motivo non nodo nullo o ogni per produci prova
quando restituisci riprendi ripeti risorsa scegli se sospendi struttura tela
usa vero
```

I comandi del servizio web (`servizio`, `percorso`, `ricevi`, `rispondi`, `ascolta`, `monta`,
`porta`, `su`) sono **parole contestuali**, non riservate: il lessico li tratta come
identificatori comuni e il parser li riconosce solo all'inizio di una riga di comando. Per
questo `filo porta : 8080` è lecito e `porta` resta un nome utilizzabile.

> Correzione rispetto alla versione precedente di questo documento: `servizio`, `percorso`,
> `ricevi`, `rispondi`, `ascolta`, `monta` e `porta` erano elencati fra le parole riservate,
> in contraddizione con l'art. 3.3 della specifica e con il lessico reale
> (`Trama-后端语言/解释器/C语言版/src/tm_lessico.c`), che ne riserva 49. L'elenco è ora quello effettivo.

---

## 2. Unità di compilazione

```ebnf
programma            = { importazione | esportazione } , { dichiarazione | istruzione } ,
                       FINE_FILE ;

importazione         = "usa" , percorso_modulo , [ "come" , IDENTIFICATORE ]
                     | "usa" , percorso_modulo , "di" , "{" , elenco_nomi , "}" ;
percorso_modulo      = IDENTIFICATORE , { "/" , IDENTIFICATORE } ;
elenco_nomi          = IDENTIFICATORE , { ";" , IDENTIFICATORE } ;

esportazione         = "esporta" , ( elenco_nomi | ε ) ;

dichiarazione        = dichiarazione_filo
                     | dichiarazione_nodo
                     | dichiarazione_azione
                     | dichiarazione_motivo
                     | dichiarazione_struttura
                     | dichiarazione_tela
                     | dichiarazione_servizio
                     | dichiarazione_risorsa ;

istruzione           = istruzione_mostra
                     | istruzione_aggiorna
                     | istruzione_applica
                     | istruzione_esegui
                     | istruzione_se
                     | istruzione_scegli
                     | istruzione_per
                     | istruzione_ripeti
                     | istruzione_mentre
                     | istruzione_prova
                     | istruzione_lancia
                     | istruzione_attendi
                     | istruzione_sospendi
                     | istruzione_usa_risorsa
                     | istruzione_chiudi_risorsa
                     | espressione , FINE_RIGA ;
```

---

## 3. Fili

```ebnf
dichiarazione_filo   = "filo" , IDENTIFICATORE , tipo_filo , FINE_RIGA ;
tipo_filo            = [ ":" , [ tipo ] , ( "=" | ":" | "con" ) , espressione ]
                     | [ ":" , tipo , [ "fisso" ] ]
                     | ε ;
(* «fisso» può seguire qualunque forma con valore *)
valore_filo          = ( "=" | ":" | "con" ) , espressione , [ "fisso" ] ;

blocco_fili          = "fili" , FINE_RIGA , INDENTAZIONE ,
                       { dichiarazione_filo_senza_parola } , DEDENTAZIONE ;
dichiarazione_filo_senza_parola
                     = IDENTIFICATORE , tipo_filo ;

istruzione_aggiorna  = "aggiorna" , espressione_posizione , ( "con" | "=" ) , espressione ,
                       FINE_RIGA ;
espressione_posizione= IDENTIFICATORE , { accesso } ;
accesso              = "." , IDENTIFICATORE | "[" , espressione , "]" ;
```

Forme effettivamente accettate (tutte verificate sui due interpreti):

```trama
filo a                                  # nullo, tipo inferito
filo b : 1                              # valore, tipo inferito
filo c = 2                              # equivalente a «: 2»
filo d con 3                            # equivalente a «: 3»
filo tipo_senza_valore : intero    # dichiarazione senza valore: vale nullo
filo f : intero = 4
filo g : intero con 5
filo h : intero = 6 fisso               # non aggiornabile
```

Il blocco `fili` introduce più dichiarazioni nello stesso ambito, senza ripetere `filo`; le
sue voci appartengono alle dichiarazioni di primo livello del modulo (non sono istruzioni).

---

## 4. Nodi

```ebnf
dichiarazione_nodo   = "nodo" , IDENTIFICATORE , [ ":" , tipo ] , FINE_RIGA ,
                       INDENTAZIONE , corpo_nodo , DEDENTAZIONE ,
                       [ "chiudi" , [ "nodo" ] , FINE_RIGA ] ;

corpo_nodo           = espressione_intreccio | espressione_se | espressione_scelta
                     | espressione_collezione ;

espressione_intreccio= "intreccia" , ( espressione , FINE_RIGA
                                      | FINE_RIGA , INDENTAZIONE , espressione ,
                                        DEDENTAZIONE ) ;
```

Il corpo di un nodo può essere direttamente un `se`, uno `scegli` o un `ogni`, senza la parola
`intreccia`; `intreccia` è obbligatorio quando il corpo è un'espressione semplice. La catena
`quando … altrimenti` si usa **dopo** `intreccia`:

```trama
nodo stato
    intreccia
        quando quantità < soglia : «Insufficiente»
        altrimenti : «Disponibile»
    chiudi scelta
```

```trama
nodo scelto                      # «scegli» direttamente come corpo
    scegli codice
        caso 1 : «uno»
        altrimenti : «altro»

nodo filtrati                    # «ogni» direttamente come corpo
    ogni prezzo in prezzi
        quando prezzo > 20 : produci prezzo
```

`chiudi scelta` è facoltativo quando la dedentazione delimita già la costruzione. La catena
`quando` da sola, senza `intreccia`, produce `TR-0201`: non è un corpo di nodo ammesso.

> Correzione: la versione precedente di questo documento elencava `espressione_scelta` e
> `espressione_collezione` fra i corpi possibili del nodo **e** elencava `quando` fra le parole
> che possono aprire un corpo. La verifica sui due interpreti mostra che `scegli` e `ogni` sono
> ammessi, mentre `quando` da solo no.

---

## 5. Motivi e azioni

```ebnf
dichiarazione_motivo = "motivo" , IDENTIFICATORE , FINE_RIGA ,
                       INDENTAZIONE , [ firma_motivo ] , corpo_motivo , DEDENTAZIONE ;
firma_motivo         = blocco_parametri , [ "→" , tipo ] , FINE_RIGA ;
blocco_parametri     = "fili" , parametro , { ";" , parametro } ;
parametro            = IDENTIFICATORE , [ ":" , tipo ] , [ "=" , espressione ] ;

corpo_motivo         = { dichiarazione | istruzione } , ( "restituisci" , [ espressione ] ,
                       FINE_RIGA ) ;

dichiarazione_azione = "azione" , IDENTIFICATORE , FINE_RIGA ,
                       INDENTAZIONE , [ firma_motivo ] , corpo_azione , DEDENTAZIONE ;
corpo_azione         = { dichiarazione | istruzione } , [ "restituisci" , [ espressione ] ,
                       FINE_RIGA ] ;

istruzione_applica   = "applica" , IDENTIFICATORE , [ "con" , argomenti ] , FINE_RIGA ,
                       INDENTAZIONE , { "annoda" , legame } , DEDENTAZIONE ;
argomenti            = argomento , { ";" , argomento } ;
argomento            = [ IDENTIFICATORE , ":" ] , espressione ;
legame               = IDENTIFICATORE
                     | "(" , IDENTIFICATORE , { ";" , IDENTIFICATORE } , ")"
                     | IDENTIFICATORE , "come" , IDENTIFICATORE ;
```

---

## 6. Strutture

```ebnf
dichiarazione_struttura = "struttura" , IDENTIFICATORE , FINE_RIGA , INDENTAZIONE ,
                          { "campo" , IDENTIFICATORE , ":" , tipo ,
                            [ "=" , espressione ] , FINE_RIGA } , DEDENTAZIONE ;

costruzione_struttura   = IDENTIFICATORE , "(" , [ argomenti ] , ")" ;
```

---

## 7. Tele e servizi

```ebnf
dichiarazione_tela   = "tela" , TESTO , FINE_RIGA , INDENTAZIONE ,
                       { dichiarazione | istruzione } ,
                       [ "chiudi" , [ "tela" ] , FINE_RIGA ] , DEDENTAZIONE ;

dichiarazione_servizio = "servizio" , IDENTIFICATORE , FINE_RIGA , INDENTAZIONE ,
                       { opzione_servizio } , { blocco_percorso } ,
                       [ "chiudi" , [ "servizio" ] , FINE_RIGA ] , DEDENTAZIONE ;
opzione_servizio     = "ascolta" , "porta" , INTERO , FINE_RIGA
                     | "monta" , "cartella" , espressione , "su" , espressione , FINE_RIGA ;
blocco_percorso      = "percorso" , espressione , [ "metodo" , IDENTIFICATORE ] , FINE_RIGA ,
                       INDENTAZIONE , { dichiarazione | istruzione } , DEDENTAZIONE ;
istruzione_ricevi    = "ricevi" , IDENTIFICATORE , FINE_RIGA ;
istruzione_rispondi  = "rispondi" , espressione , FINE_RIGA ;
```

---

## 8. Espressioni

```ebnf
espressione          = espressione_o ;

espressione_o        = espressione_coalescenza , { "o" , espressione_coalescenza } ;
espressione_coalescenza = espressione_e , [ "??" , espressione_coalescenza ] ;
espressione_e        = espressione_non , { "e" , espressione_non } ;
espressione_non      = [ "non" ] , espressione_uguaglianza ;
espressione_uguaglianza = espressione_confronto ,
                       { ( "=" | "==" | "≠" | "!=" | "<>" ) , espressione_confronto } ;
espressione_confronto= espressione_intervallo ,
                       { ( "<" | "<=" | "≤" | ">" | ">=" | "≥" ) , espressione_intervallo } ;
espressione_intervallo = espressione_somma , [ ( ".." | "..=" ) , espressione_somma ] ;
espressione_somma    = espressione_prodotto ,
                       { ( "+" | "-" | "−" ) , espressione_prodotto } ;
espressione_prodotto = espressione_potenza ,
                       { ( "*" | "·" | "/" | "÷" | "//" | "%" ) , espressione_potenza } ;
espressione_potenza  = espressione_unaria , [ "^" , espressione_potenza ] ;
espressione_unaria   = ( "-" | "−" | "+" ) , espressione_unaria | espressione_postfissa ;
espressione_postfissa= primario , { accesso | indicizzazione | chiamata | trasformazione } ;
accesso              = ( "." | "?." ) , IDENTIFICATORE , [ chiamata_argomenti ] ;
indicizzazione       = "[" , [ espressione ] , "]" ;
chiamata             = chiamata_argomenti ;
chiamata_argomenti   = "(" , [ argomenti_chiamata ] , ")" ;
argomenti_chiamata   = argomento , { ";" , argomento } ;
trasformazione       = "→" , IDENTIFICATORE , [ chiamata_argomenti ] ;

primario             = INTERO | DECIMALE | REALE | TESTO
                     | "vero" | "falso" | "nullo"
                     | IDENTIFICATORE
                     | "@" , IDENTIFICATORE
                     | lista | insieme | mappa | tupla
                     | "(" , espressione , ")"
                     | espressione_se
                     | espressione_scelta
                     | espressione_collezione
                     | accesso_libreria ;

lista                = "[" , [ espressione , { ";" , espressione } ] , "]" ;
record               = "(" , IDENTIFICATORE , ":" , espressione ,
                       { ";" , IDENTIFICATORE , ":" , espressione } , ")" ;
insieme              = "{" , [ espressione , { ";" , espressione } ] , "}" ;
tupla                = "(" , espressione , ";" , espressione , { ";" , espressione } , ")" ;
tupla_vuota          = "(" , ")" ;
mappa_vuota          = "{" , "}" ;
mappa                = "{" , [ voce_mappa , { ";" , voce_mappa } ] , "}" ;
voce_mappa           = espressione , ":" , espressione ;

accesso_libreria     = IDENTIFICATORE , "." , IDENTIFICATORE ;
```

### 8.1 Condizione come espressione

```ebnf
espressione_se       = "se" , espressione , FINE_RIGA , INDENTAZIONE , espressione ,
                       DEDENTAZIONE , { "altrimenti" , "se" , espressione , FINE_RIGA ,
                       INDENTAZIONE , espressione , DEDENTAZIONE } ,
                       "altrimenti" , FINE_RIGA , INDENTAZIONE , espressione , DEDENTAZIONE ,
                       "chiudi" , [ "se" ] , FINE_RIGA ;
```

### 8.2 Scelta multipla

```ebnf
espressione_scelta   = "scegli" , espressione , FINE_RIGA , INDENTAZIONE ,
                       ramo_caso , { ramo_caso } , ramo_altrimenti ,
                       [ "chiudi" , [ "scelta" ] , FINE_RIGA ] , DEDENTAZIONE ;
ramo_caso            = "caso" , espressione , { ";" , espressione } , ":" ,
                       ( espressione , FINE_RIGA
                       | FINE_RIGA , INDENTAZIONE , { espressione , FINE_RIGA } ,
                         DEDENTAZIONE ) ;
ramo_altrimenti      = "altrimenti" , ":" ,
                       ( espressione , FINE_RIGA
                       | FINE_RIGA , INDENTAZIONE , espressione , FINE_RIGA , DEDENTAZIONE ) ;
```

Nella forma espressione, `altrimenti` è obbligatorio: senza di esso il parser produce
`TR-0201`, perché la scelta deve coprire tutti i valori. `chiudi scelta` è facoltativo quando
la dedentazione delimita già la costruzione. I `caso` si confrontano con `=` strutturale e
ammettono più valori separati da `;`.

Nella forma istruzione il `:` è obbligatorio e il corpo è un blocco rientrato; un valore
inline dopo `:` **non** è ammesso (`caso 1 : mostra «uno»` produce `TR-0201`).

### 8.3 Collezioni

```ebnf
espressione_collezione = "ogni" , IDENTIFICATORE , "in" , espressione , FINE_RIGA ,
                       INDENTAZIONE , corpo_collezione , DEDENTAZIONE ,
                       [ "chiudi" , [ "trama" ] , FINE_RIGA ] ;
corpo_collezione     = { "produci" , espressione , FINE_RIGA }
                     | "quando" , espressione , ( ":" , [ "produci" ] , espressione , FINE_RIGA
                       | FINE_RIGA , [ INDENTAZIONE , "produci" , espressione , FINE_RIGA ] ,
                         DEDENTAZIONE ) ;
```

Il corpo di una collezione può contenere **un solo** `produci` significativo: se ne compaiono
due, il secondo sostituisce il primo (l'ultimo vince, come nel parser reale, verificato con
`produci v` seguito da `produci v + 10`).

La forma `ogni … produci …` **non** può essere usata come argomento di una chiamata: dopo
`ogni nome in espressione` il parser vuole la fine della riga logica e un blocco rientrato, e
dentro le parentesi di una chiamata quel blocco non può iniziare. Sia
`somma(ogni x in xs produci x)` sia `somma(ogni x in xs` + newline + `produci x` + `chiudi trama)`
producono `TR-0201` (verificato su entrambi gli interpreti). La forma corretta separa il calcolo
dal suo uso:

```trama
filo righe : [(2; 3)]

nodo imponibili
    intreccia ogni riga in righe
        produci riga[0] × riga[1]
    chiudi trama

nodo totale_carrello
    intreccia somma(imponibili)
```

> Correzione: la versione precedente di questo documento mostrava
> `somma(ogni riga in righe produci riga.prezzo × riga.quantità)` e, in una nota successiva,
> la variante multilinea dentro la chiamata. Nessuna delle due è accettata dai parser: la
> collezione va calcolata in un nodo a sé, poi passata alla funzione.

---

## 9. Istruzioni di controllo

```ebnf
istruzione_se        = "se" , espressione , FINE_RIGA , INDENTAZIONE , blocco ,
                       DEDENTAZIONE ,
                       { "altrimenti" , "se" , espressione , FINE_RIGA , INDENTAZIONE ,
                         blocco , DEDENTAZIONE } ,
                       [ "altrimenti" , FINE_RIGA , INDENTAZIONE , blocco , DEDENTAZIONE ] ,
                       "chiudi" , [ "se" ] , FINE_RIGA ;
blocco               = { dichiarazione | istruzione } ;

istruzione_scegli    = "scegli" , espressione , FINE_RIGA , INDENTAZIONE ,
                       { "caso" , espressione , { ";" , espressione } , ":" , FINE_RIGA ,
                         INDENTAZIONE , blocco , DEDENTAZIONE } ,
                       [ "altrimenti" , ":" , FINE_RIGA , INDENTAZIONE , blocco ,
                         DEDENTAZIONE ] ,
                       "chiudi" , [ "scelta" ] , FINE_RIGA ;

istruzione_per       = "per" , "ogni" , IDENTIFICATORE , "in" , espressione , FINE_RIGA ,
                       INDENTAZIONE , blocco , DEDENTAZIONE ,
                       [ "chiudi" , [ "per" ] , FINE_RIGA ] ;

istruzione_ripeti    = "ripeti" , espressione , [ "volte" ] , FINE_RIGA ,
                       INDENTAZIONE , blocco , DEDENTAZIONE ,
                       [ "chiudi" , [ "ripeti" ] , FINE_RIGA ] ;

istruzione_mentre    = "mentre" , espressione , FINE_RIGA , INDENTAZIONE , blocco ,
                       DEDENTAZIONE , [ "chiudi" , [ "mentre" ] , FINE_RIGA ] ;
```

## 10. Errori, attività, risorse

```ebnf
istruzione_prova     = "prova" , FINE_RIGA , INDENTAZIONE , blocco , DEDENTAZIONE ,
                       "riprendi" , IDENTIFICATORE , FINE_RIGA ,
                       INDENTAZIONE , blocco , DEDENTAZIONE ,
                       [ "finalmente" , FINE_RIGA , INDENTAZIONE , blocco , DEDENTAZIONE ] ,
                       "chiudi" , [ "prova" ] , FINE_RIGA ;
istruzione_lancia    = "lancia" , espressione , FINE_RIGA ;
istruzione_attendi   = "attendi" , ( espressione , [ "entro" , espressione ]
                                   | "attività" , espressione , [ "entro" , espressione ]
                                   | "evento" , espressione , [ "entro" , espressione ] )
                       , FINE_RIGA ;
istruzione_sospendi  = "sospendi" , [ "attività" , espressione ] , FINE_RIGA ;
istruzione_usa_risorsa = "usa" , "risorsa" , IDENTIFICATORE , "=" , espressione , FINE_RIGA ,
                       INDENTAZIONE , blocco , DEDENTAZIONE , "chiudi" , "uso" , FINE_RIGA ;
dichiarazione_risorsa = "risorsa" , IDENTIFICATORE , "=" , espressione , FINE_RIGA ;
istruzione_chiudi_risorsa = "chiudi" , "risorsa" , IDENTIFICATORE , FINE_RIGA ;
```

## 11. Effetti

```ebnf
istruzione_esegui    = "esegui" , espressione , [ "una" , "volta" ]
                       [ "entro" , espressione ] , FINE_RIGA ;
```

## 12. Istruzioni semplici

```ebnf
istruzione_mostra    = "mostra" , [ espressione ] , FINE_RIGA ;
```

---

## 13. Regole di risoluzione delle ambiguità

1. **`{ … }`**: insieme se gli elementi sono espressioni; mappa se compare `:` tra due
   espressioni di primo livello. Il parser decide guardando il primo `:` a livello di
   parentesi.
2. **`( … )`**: tupla se contiene almeno un `;`; altrimenti raggruppamento o argomenti di
   chiamata secondo il contesto.
3. **`chiudi`**: chiude il blocco aperto più interno. Il nome facoltativo che lo segue, se
   presente, deve corrispondere al tipo del blocco (tela, nodo, motivo, azione, se, scelta,
   per, ripeti, mentre, prova, servizio, struttura).
4. **`se` come espressione o istruzione**: se dopo il blocco compare `altrimenti` seguito da
   un'altra espressione, e la costruzione è in posizione di espressione (dentro `intreccia`
   o assegnamento), è un'espressione condizionale; altrimenti è un'istruzione.
5. **`con`**: introduce gli argomenti in `aggiorna … con …` e in `applica … con …`; non è un
   operatore.
6. **`metodo`**: parola contestuale, riconosciuta solo dopo `percorso espressione`.
7. **`@nome`**: identifica un nome anche se coincide con una parola chiave.

---

## Appendice — Grammatica di Trama Tessuto

Il linguaggio frontend Tessuto ha una grammatica separata, con estensione `.tessuto`:
[`Tessuto-前端语言/文档/03-形式语法EBNF.md`](../../Tessuto-前端语言/文档/03-形式语法EBNF.md).
