import Cocoa
import WebKit

final class BrowserDelegate: NSObject, NSApplicationDelegate, NSWindowDelegate, WKNavigationDelegate, WKUIDelegate, NSTextFieldDelegate {
    var window: NSWindow?
    var webView: WKWebView?
    var addressField: NSTextField?
    var backButton: NSButton?
    var forwardButton: NSButton?
    var reloadButton: NSButton?
    var timer: Timer?
    var lastCommand = 0

    /// 起始地址：优先读取环境变量 TRAMA_URL，否则打开 Tessuto 开发服务器。
    private let homeURL = ProcessInfo.processInfo.environment["TRAMA_URL"]
        ?? "http://127.0.0.1:5173/"
    private let commandPath = "/tmp/trama_browser_command.json"
    private let ackPath = "/tmp/trama_browser_ack.json"
    private let readyPath = "/tmp/trama_browser_ready.json"

    func applicationDidFinishLaunching(_ notification: Notification) {
        let frame = NSRect(x: 0, y: 0, width: 1280, height: 820)
        let window = NSWindow(
            contentRect: frame,
            styleMask: [.titled, .closable, .miniaturizable, .resizable],
            backing: .buffered,
            defer: false
        )
        window.title = "Trama 浏览器"
        window.minSize = NSSize(width: 900, height: 640)
        window.isReleasedWhenClosed = false
        window.delegate = self
        window.setFrameOrigin(NSPoint(x: 70, y: 90))

        let content = NSView(frame: frame)
        window.contentView = content

        let toolbarHeight: CGFloat = 52
        let toolbar = NSView(frame: NSRect(x: 0, y: frame.height - toolbarHeight, width: frame.width, height: toolbarHeight))
        toolbar.autoresizingMask = [.width, .minYMargin]
        toolbar.wantsLayer = true
        toolbar.layer?.backgroundColor = NSColor(calibratedWhite: 0.96, alpha: 1).cgColor
        content.addSubview(toolbar)

        let separator = NSBox(frame: NSRect(x: 0, y: 0, width: frame.width, height: 1))
        separator.boxType = .separator
        separator.autoresizingMask = [.width, .maxYMargin]
        toolbar.addSubview(separator)

        let buttonWidth: CGFloat = 38
        let gap: CGFloat = 8
        let left: CGFloat = 12
        backButton = makeButton(title: "←", action: #selector(goBack))
        forwardButton = makeButton(title: "→", action: #selector(goForward))
        reloadButton = makeButton(title: "⟳", action: #selector(reloadPage))

        backButton?.frame = NSRect(x: left, y: 9, width: buttonWidth, height: 34)
        forwardButton?.frame = NSRect(x: left + buttonWidth + gap, y: 9, width: buttonWidth, height: 34)
        reloadButton?.frame = NSRect(x: left + (buttonWidth + gap) * 2, y: 9, width: buttonWidth, height: 34)

        for button in [backButton, forwardButton, reloadButton] {
            if let button = button { toolbar.addSubview(button) }
        }

        let fieldX = left + (buttonWidth + gap) * 3
        let field = NSTextField(frame: NSRect(x: fieldX, y: 9, width: frame.width - fieldX - 16, height: 34))
        field.autoresizingMask = [.width]
        field.font = NSFont.monospacedSystemFont(ofSize: 12.5, weight: .regular)
        field.placeholderString = homeURL
        field.stringValue = homeURL
        field.focusRingType = .none
        field.bezelStyle = .roundedBezel
        field.target = self
        field.action = #selector(loadAddress)
        field.delegate = self
        toolbar.addSubview(field)
        addressField = field

        let configuration = WKWebViewConfiguration()
        configuration.websiteDataStore = .default()

        let web = WKWebView(frame: NSRect(x: 0, y: 0, width: frame.width, height: frame.height - toolbarHeight), configuration: configuration)
        web.autoresizingMask = [.width, .height]
        web.navigationDelegate = self
        web.uiDelegate = self
        content.addSubview(web)

        window.makeKeyAndOrderFront(nil)
        NSApp.activate(ignoringOtherApps: true)

        self.window = window
        self.webView = web
        avvia_automazione()
        carica(homeURL)
    }

    private func scrivi_json(_ valore: [String: Any], _ percorso: String) {
        guard let dati = try? JSONSerialization.data(withJSONObject: valore, options: []) else { return }
        try? dati.write(to: URL(fileURLWithPath: percorso), options: .atomic)
    }

    private func avvia_automazione() {
        try? FileManager.default.removeItem(atPath: commandPath)
        try? FileManager.default.removeItem(atPath: ackPath)
        scrivi_json(["ready": true, "window": window?.windowNumber ?? 0], readyPath)
        timer = Timer.scheduledTimer(withTimeInterval: 0.25, repeats: true) { [weak self] _ in
            self?.controlla_comando()
            self?.sincronizza_indirizzo()
        }
    }

    private func sincronizza_indirizzo() {
        guard let campo = addressField, campo.currentEditor() == nil,
              let url = webView?.url?.absoluteString else { return }
        if campo.stringValue != url {
            campo.stringValue = url
        }
    }

    private func controlla_comando() {
        guard let dati = FileManager.default.contents(atPath: commandPath),
              let oggetto = try? JSONSerialization.jsonObject(with: dati) as? [String: Any],
              let sequenza = oggetto["seq"] as? Int,
              sequenza > lastCommand else { return }
        lastCommand = sequenza
        let azione = (oggetto["action"] as? String) ?? ""
        if azione == "address", let valore = oggetto["value"] as? String {
            addressField?.stringValue = valore
            scrivi_json(["seq": sequenza, "ok": true], ackPath)
        } else if azione == "navigate", let indirizzo = oggetto["url"] as? String {
            carica(indirizzo)
            scrivi_json(["seq": sequenza, "ok": true], ackPath)
        } else if azione == "reload" {
            webView?.reload()
            scrivi_json(["seq": sequenza, "ok": true], ackPath)
        } else if azione == "js", let script = oggetto["javascript"] as? String {
            webView?.evaluateJavaScript(script) { [weak self] risultato, errore in
                let messaggio = errore?.localizedDescription ?? ""
                self?.scrivi_json([
                    "seq": sequenza,
                    "ok": errore == nil,
                    "error": messaggio,
                    "result": risultato.map { String(describing: $0) } ?? ""
                ], self?.ackPath ?? "/tmp/trama_browser_ack.json")
            }
        } else {
            scrivi_json(["seq": sequenza, "ok": false, "error": "azione sconosciuta"], ackPath)
        }
    }

    private func makeButton(title: String, action: Selector) -> NSButton {
        let button = NSButton(title: title, target: self, action: action)
        button.bezelStyle = .rounded
        button.font = NSFont.systemFont(ofSize: 16, weight: .medium)
        button.setButtonType(.momentaryPushIn)
        return button
    }

    private func carica(_ testo: String) {
        var indirizzo = testo.trimmingCharacters(in: .whitespacesAndNewlines)
        if indirizzo.isEmpty { indirizzo = homeURL }
        if !indirizzo.hasPrefix("http://") && !indirizzo.hasPrefix("https://") {
            indirizzo = "http://" + indirizzo
        }
        guard let url = URL(string: indirizzo) else { return }
        addressField?.stringValue = indirizzo
        var richiesta = URLRequest(url: url)
        richiesta.cachePolicy = .reloadIgnoringLocalCacheData
        webView?.load(richiesta)
    }

    @objc func loadAddress() {
        carica(addressField?.stringValue ?? homeURL)
    }

    @objc func goBack() {
        if webView?.canGoBack == true { webView?.goBack() }
    }

    @objc func goForward() {
        if webView?.canGoForward == true { webView?.goForward() }
    }

    @objc func reloadPage() {
        webView?.reloadFromOrigin()
    }

    // MARK: - WKUIDelegate
    // Senza questo delegato il click su <input type="file"> non fa nulla:
    // WKWebView non apre da solo il pannello di selezione del sistema.
    func webView(_ webView: WKWebView,
                 runOpenPanelWith parameters: WKOpenPanelParameters,
                 initiatedByFrame frame: WKFrameInfo,
                 completionHandler: @escaping ([URL]?) -> Void) {
        let pannello = NSOpenPanel()
        pannello.canChooseFiles = true
        pannello.canChooseDirectories = false
        pannello.allowsMultipleSelection = parameters.allowsMultipleSelection
        if #available(macOS 12.0, *) {
            if parameters.allowsDirectories {
                pannello.canChooseDirectories = true
            }
        }
        pannello.beginSheetModal(for: window!) { risposta in
            guard risposta == .OK else {
                completionHandler(nil)
                return
            }
            completionHandler(pannello.urls)
        }
    }

    func webView(_ webView: WKWebView,
                 runJavaScriptAlertPanelWithMessage message: String,
                 initiatedByFrame frame: WKFrameInfo,
                 completionHandler: @escaping () -> Void) {
        let avviso = NSAlert()
        avviso.messageText = message
        avviso.addButton(withTitle: "好")
        avviso.beginSheetModal(for: window!) { _ in completionHandler() }
    }

    func webView(_ webView: WKWebView,
                 runJavaScriptConfirmPanelWithMessage message: String,
                 initiatedByFrame frame: WKFrameInfo,
                 completionHandler: @escaping (Bool) -> Void) {
        let avviso = NSAlert()
        avviso.messageText = message
        avviso.addButton(withTitle: "确定")
        avviso.addButton(withTitle: "取消")
        avviso.beginSheetModal(for: window!) { risposta in
            completionHandler(risposta == .alertFirstButtonReturn)
        }
    }

    func webView(_ webView: WKWebView, didFinish navigation: WKNavigation!) {
        addressField?.stringValue = webView.url?.absoluteString ?? homeURL
    }

    func webView(_ webView: WKWebView, didFail navigation: WKNavigation!, withError error: Error) {
        addressField?.stringValue = webView.url?.absoluteString ?? homeURL
    }

    func windowWillClose(_ notification: Notification) {
        NSApp.terminate(nil)
    }
}

let app = NSApplication.shared
let delegate = BrowserDelegate()
app.delegate = delegate
app.setActivationPolicy(.regular)

let mainMenu = NSMenu()
let appItem = NSMenuItem()
mainMenu.addItem(appItem)
let appMenu = NSMenu()
app.appearance = NSAppearance(named: .aqua)
appMenu.addItem(withTitle: "退出", action: #selector(NSApplication.terminate(_:)), keyEquivalent: "q")
appItem.submenu = appMenu
app.mainMenu = mainMenu

app.run()
