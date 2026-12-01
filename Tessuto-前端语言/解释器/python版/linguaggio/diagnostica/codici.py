"""Tavolozza dei codici di errore e delle categorie diagnostiche di Trama.

Ogni errore del linguaggio ha un codice stabile `TR-nnnn`. I codici sono raggruppati per
categoria, in modo che un programmatore possa riconoscere a colpo d'occhio la fase che ha
prodotto la diagnosi.
"""

from __future__ import annotations

CATEGORIE = {
    "00": "errore interno dell'interprete",
    "01": "analisi lessicale",
    "02": "analisi sintattica e dichiarazioni",
    "03": "tipi e valori",
    "04": "rete e dipendenze",
    "05": "motivi e applicazioni",
    "06": "risorse, effetti e attività",
    "07": "moduli",
    "08": "servizi web",
    "09": "libreria standard",
}

#: Codici usati dal linguaggio e dal runtime.
CODICI = {
    # --- lessico ---
    "TR-0101": "carattere non riconosciuto",
    "TR-0102": "letterale numerico malformato",
    "TR-0103": "identificatore non valido",
    "TR-0104": "indentazione incoerente",
    "TR-0105": "tabulazione mischiata a spazi nell'indentazione",
    "TR-0106": "testo non chiuso",
    "TR-0107": "sequenza di escape non valida",
    "TR-0108": "interpolazione non chiusa",
    "TR-0109": "commento di blocco non chiuso",
    "TR-0110": "carattere di controllo non ammesso",
    # --- sintassi ---
    "TR-0201": "simbolo inatteso",
    "TR-0202": "fine del file inattesa",
    "TR-0203": "atteso un nome dopo la parola chiave",
    "TR-0204": "nome già dichiarato in questo ambito",
    "TR-0205": "atteso un blocco rientrato",
    "TR-0206": "atteso «chiudi»",
    "TR-0207": "«chiudi» senza blocco corrispondente",
    "TR-0208": "etichetta di chiusura non corrispondente",
    "TR-0209": "dichiarazione non valida al primo livello",
    "TR-0210": "parametro malformato",
    "TR-0211": "«restituisci» fuori da un motivo o da un'azione",
    "TR-0212": "effetto non consentito in un nodo puro",
    "TR-0213": "struttura sintattica non ancora supportata",
    "TR-0214": "atteso «con» o «=»",
    # --- tipi ---
    "TR-0301": "tipo sconosciuto",
    "TR-0302": "valore nullo dove è richiesto un tipo non facoltativo",
    "TR-0303": "valore non compatibile con il tipo dichiarato",
    "TR-0304": "operazione non definita per i tipi indicati",
    "TR-0305": "confronto non definito per i tipi indicati",
    "TR-0306": "divisione per zero",
    "TR-0307": "condizione non logica",
    "TR-0308": "indice fuori dai limiti",
    "TR-0309": "istruzione di controllo non ammessa in un'espressione",
    "TR-0310": "tentativo di aggiornare un filo fisso",
    "TR-0311": "chiave assente nella mappa",
    "TR-0312": "campo inesistente nella struttura",
    "TR-0313": "conversione non possibile",
    "TR-0314": "arità della chiamata errata",
    "TR-0315": "tipo non ancora dichiarato",
    "TR-0316": "valore non serializzabile",
    # --- rete ---
    "TR-0401": "dipendenza circolare",
    "TR-0402": "nodo inesistente",
    "TR-0403": "nome non dichiarato",
    "TR-0404": "nodo già in esecuzione (ricorsione non ammessa)",
    "TR-0405": "rete non valida",
    "TR-0406": "lettura di un filo senza valore",
    "TR-0407": "nodo fallito in precedenza",
    "TR-0408": "versione del filo non monotona",
    # --- motivi ---
    "TR-0501": "motivo inesistente",
    "TR-0502": "parametro obbligatorio mancante",
    "TR-0503": "parametro sconosciuto",
    "TR-0504": "parametro fornito due volte",
    "TR-0505": "argomento non compatibile con il tipo del parametro",
    "TR-0506": "tipo di restituzione non compatibile",
    "TR-0507": "limite di profondità delle chiamate superato",
    "TR-0508": "motivo usato come valore senza applicazione",
    # --- risorse, effetti, attività ---
    "TR-0601": "risorsa non disponibile",
    "TR-0602": "operazione scaduta",
    "TR-0603": "attesa scaduta",
    "TR-0604": "risorsa già chiusa",
    "TR-0605": "azione fallita",
    "TR-0606": "effetto non consentito fuori da un'azione",
    "TR-0607": "attività annullata",
    # --- moduli ---
    "TR-0701": "modulo non trovato",
    "TR-0702": "importazione circolare",
    "TR-0703": "membro inesistente nel modulo",
    "TR-0704": "membro privato",
    "TR-0705": "manifesto del progetto non valido",
    # --- servizi web ---
    "TR-0801": "porta già occupata",
    "TR-0802": "percorso già registrato",
    "TR-0803": "richiesta non valida",
    "TR-0804": "sessione scaduta",
    "TR-0805": "credenziali non valide",
    "TR-0806": "accesso negato",
    "TR-0807": "token CSRF non valido",
    "TR-0808": "modello di pagina non trovato",
    # --- libreria standard ---
    "TR-0901": "argomento non valido per la funzione di libreria",
    "TR-0902": "errore del database",
    "TR-0903": "errore di rete",
    "TR-0904": "errore del file system",
    "TR-0905": "errore di comunicazione MQTT",
    "TR-0906": "dipendenza esterna non disponibile",
    "TR-0907": "errore nella generazione del documento",
    # --- interno ---
    "TR-0001": "errore interno dell'interprete",
    "TR-0002": "risorsa interna mancante",
}


def categoria(codice: str) -> str:
    """Restituisce la descrizione della categoria di un codice."""
    gruppo = codice[3:5]
    return CATEGORIE.get(gruppo, "errore sconosciuto")


def descrizione(codice: str) -> str:
    """Restituisce la descrizione breve associata a un codice."""
    return CODICI.get(codice, "errore non catalogato")
