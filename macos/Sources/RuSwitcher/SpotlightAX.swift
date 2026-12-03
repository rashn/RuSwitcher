import AppKit
import ApplicationServices
import CoreGraphics

/// issue #16: Spotlight «съедает» первый Backspace серого автодополнения, из-за чего
/// обычная конверсия (стирание клавишами) оставляет лишнюю букву. Spotlight — защищённая
/// поверхность: не отдаётся как frontmost-приложение и не участвует в system-wide AX-фокусе,
/// НО его окно видно в CGWindowList (owner "Spotlight"), а процесс com.apple.Spotlight
/// отдаёт своё поле адресным AX-запросом (проверено живым захватом 2026-08-01).
enum SpotlightAX {
    static let spotlight = "com.apple.Spotlight"
    /// macOS 27: поиск и панель «Приложения» рисует Siri AI (окно «Siri», поле AXSearchField),
    /// а Spotlight.app больше не запускается (#53, #56, #47). Подсказка там та же и так же
    /// съедает первый Backspace.
    static let siriAI = "com.apple.campo"

    /// Активен ли системный поиск ПРЯМО СЕЙЧАС как цель ввода. Гейт намеренно строгий: перед
    /// деструктивной заменой (Cmd+A + вставка) нельзя ошибиться — иначе затрём документ в
    /// другом приложении (skeptic-находка). Поэтому требуем ОБА признака у одного процесса:
    ///   1) его окно на экране и полностью видимо (alpha≈1, не в анимации закрытия —
    ///      во время fade-out окно ещё в списке, но фокус уже ушёл в редактор);
    ///   2) процесс реально держит сфокусированное текстовое поле (когда поиск закрывается,
    ///      фокус уходит → поля нет → гейт закрыт). У Siri AI — только поле поиска: окно
    ///      целиком переписывать можно только там.
    /// Siri AI строже (ревью 3.5.1b): её панель бывает на экране с фокусом в поле поиска и после
    /// того, как ввод ушёл в другое приложение (проверено на 27.2.1). Поэтому окно — панель над
    /// приложениями (уровень выше 0, не полоска), и системный фокус ввода должен быть у неё.
    /// Не подтвердилось — путь обычный: в худшем случае останется буква, документ цел.
    /// Окно ищем по pid владельца, а не по имени: имя процесса у Siri AI «Siri».
    @MainActor
    static func isActive() -> Bool {
        let hosts = NSWorkspace.shared.runningApplications.filter {
            $0.bundleIdentifier == spotlight || $0.bundleIdentifier == siriAI
        }
        guard !hosts.isEmpty,
              let list = CGWindowListCopyWindowInfo([.optionOnScreenOnly], kCGNullWindowID) as? [[String: Any]] else {
            return false
        }
        for app in hosts {
            let pid = app.processIdentifier
            let isSiri = app.bundleIdentifier == siriAI
            // 1) полностью видимое окно процесса (alpha≈1, а не гаснущее)
            let visibleWindow = list.contains { w in
                guard (w[kCGWindowOwnerPID as String] as? pid_t) == pid,
                      ((w[kCGWindowAlpha as String] as? Double) ?? 0) > 0.9 else { return false }
                guard isSiri else { return true }
                let bounds = (w[kCGWindowBounds as String] as? NSDictionary).flatMap { CGRect(dictionaryRepresentation: $0) } ?? .zero
                return (w[kCGWindowLayer as String] as? Int ?? 0) > 0 && bounds.height >= 40
            }
            guard visibleWindow else { continue }
            if isSiri, systemFocusPid() != pid { continue }

            // 2) процесс реально держит текстовое поле в фокусе (истинная цель ввода)
            let ax = AXUIElementCreateApplication(pid)
            AXUIElementSetMessagingTimeout(ax, 0.2)
            var fRaw: AnyObject?
            guard AXUIElementCopyAttributeValue(ax, kAXFocusedUIElementAttribute as CFString, &fRaw) == .success,
                  let f = fRaw else { continue }
            let field = f as! AXUIElement
            AXUIElementSetMessagingTimeout(field, 0.2)   // гейт зовётся и из колбэка tap'а (Enter)
            var roleRaw: AnyObject?, subroleRaw: AnyObject?
            AXUIElementCopyAttributeValue(field, kAXRoleAttribute as CFString, &roleRaw)
            guard (roleRaw as? String) == (kAXTextFieldRole as String) else { continue }
            if isSiri {
                AXUIElementCopyAttributeValue(field, kAXSubroleAttribute as CFString, &subroleRaw)
                guard (subroleRaw as? String) == (kAXSearchFieldSubrole as String) else { continue }
            }
            return true
        }
        return false
    }

    /// Чей процесс сейчас получает ввод (системный AX-фокус); nil — система не ответила.
    @MainActor
    static func systemFocusPid() -> pid_t? {
        let system = AXUIElementCreateSystemWide()
        AXUIElementSetMessagingTimeout(system, 0.2)
        var raw: AnyObject?
        guard AXUIElementCopyAttributeValue(system, kAXFocusedApplicationAttribute as CFString, &raw) == .success,
              let app = raw else { return nil }
        var pid: pid_t = 0
        guard AXUIElementGetPid(app as! AXUIElement, &pid) == .success else { return nil }
        return pid
    }

    /// Для лога отладки (#47: панель «Приложения» на macOS 27 не узнаётся как Spotlight):
    /// что впереди при конвертации. Только имена процессов, уровни окон и роли AX, без
    /// заголовков окон и текста. Окна идут сверху вниз до первого обычного (уровень 0).
    @MainActor
    static func diagnostics() -> String {
        let front = NSWorkspace.shared.frontmostApplication?.bundleIdentifier ?? "?"
        var above: [String] = []
        var pids: [pid_t] = []
        let list = CGWindowListCopyWindowInfo([.optionOnScreenOnly, .excludeDesktopElements], kCGNullWindowID) as? [[String: Any]] ?? []
        for w in list {
            let bounds = (w[kCGWindowBounds as String] as? NSDictionary).flatMap { CGRect(dictionaryRepresentation: $0) } ?? .zero
            guard bounds.height >= 40 else { continue }   // значки меню-бара и полоски
            let owner = w[kCGWindowOwnerName as String] as? String ?? "?"
            let layer = w[kCGWindowLayer as String] as? Int ?? 0
            if layer == 0 { above.append("\(owner) L0"); break }
            let alpha = w[kCGWindowAlpha as String] as? Double ?? 0
            above.append(String(format: "%@ L%d a%.2f %.0fx%.0f", owner, layer, alpha, bounds.width, bounds.height))
            if let pid = w[kCGWindowOwnerPID as String] as? pid_t, !pids.contains(pid) { pids.append(pid) }
            if above.count >= 5 { break }
        }
        // У Dock всегда есть окно на весь экран над приложением, поэтому фокус спрашиваем
        // у каждого процесса из списка, а не только у верхнего.
        let focus = pids.map { pid in
            (NSRunningApplication(processIdentifier: pid)?.bundleIdentifier ?? "pid \(pid)") + " " + focusRole(pid)
        }
        let search = NSWorkspace.shared.runningApplications
            .filter { $0.bundleIdentifier == spotlight || $0.bundleIdentifier == siriAI }
            .map { ($0.bundleIdentifier ?? "?") + " " + focusRole($0.processIdentifier) }
        let input = systemFocusPid().map { NSRunningApplication(processIdentifier: $0)?.bundleIdentifier ?? "pid \($0)" } ?? "?"
        return "front=\(front) input=\(input) above=[\(above.joined(separator: ", "))] focus=[\(focus.joined(separator: ", "))] searchFocus=[\(search.joined(separator: ", "))] gate=\(isActive())"
    }

    /// Роль и подроль элемента в фокусе процесса, например «AXTextField/AXSearchField».
    @MainActor
    private static func focusRole(_ pid: pid_t) -> String {
        let ax = AXUIElementCreateApplication(pid)
        AXUIElementSetMessagingTimeout(ax, 0.2)
        var fRaw: AnyObject?
        let err = AXUIElementCopyAttributeValue(ax, kAXFocusedUIElementAttribute as CFString, &fRaw)
        guard err == .success, let f = fRaw else { return "no focus (\(err.rawValue))" }
        AXUIElementSetMessagingTimeout(f as! AXUIElement, 0.2)
        var role: AnyObject?, subrole: AnyObject?
        AXUIElementCopyAttributeValue(f as! AXUIElement, kAXRoleAttribute as CFString, &role)
        AXUIElementCopyAttributeValue(f as! AXUIElement, kAXSubroleAttribute as CFString, &subrole)
        return "\(role as? String ?? "?")/\(subrole as? String ?? "-")"
    }
}
