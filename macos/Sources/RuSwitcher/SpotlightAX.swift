import AppKit
import ApplicationServices
import CoreGraphics

/// issue #16: Spotlight «съедает» первый Backspace серого автодополнения, из-за чего
/// обычная конверсия (стирание клавишами) оставляет лишнюю букву. Spotlight — защищённая
/// поверхность: не отдаётся как frontmost-приложение и не участвует в system-wide AX-фокусе,
/// НО его окно видно в CGWindowList (owner "Spotlight"), а процесс com.apple.Spotlight
/// отдаёт своё поле адресным AX-запросом (проверено живым захватом 2026-08-01).
enum SpotlightAX {
    /// Активен ли Spotlight ПРЯМО СЕЙЧАС как цель ввода. Гейт намеренно строгий: перед
    /// деструктивной заменой (Cmd+A + вставка) нельзя ошибиться — иначе затрём документ в
    /// другом приложении (skeptic-находка). Поэтому требуем ОБА признака:
    ///   1) окно Spotlight на экране и полностью видимо (alpha≈1, не в анимации закрытия —
    ///      во время fade-out окно ещё в списке, но фокус уже ушёл в редактор);
    ///   2) процесс com.apple.Spotlight реально держит сфокусированное текстовое поле
    ///      (когда Spotlight закрывается, фокус уходит → поля нет → гейт закрыт).
    @MainActor
    static func isActive() -> Bool {
        // 1) полностью видимое окно Spotlight (alpha≈1, а не гаснущее)
        guard let list = CGWindowListCopyWindowInfo([.optionOnScreenOnly], kCGNullWindowID) as? [[String: Any]] else {
            return false
        }
        let visibleWindow = list.contains {
            ($0[kCGWindowOwnerName as String] as? String) == "Spotlight"
            && (($0[kCGWindowAlpha as String] as? Double) ?? 0) > 0.9
        }
        guard visibleWindow else { return false }

        // 2) Spotlight реально держит текстовое поле в фокусе (истинная цель ввода)
        guard let app = NSWorkspace.shared.runningApplications.first(where: {
            $0.bundleIdentifier == "com.apple.Spotlight"
        }) else { return false }
        let ax = AXUIElementCreateApplication(app.processIdentifier)
        AXUIElementSetMessagingTimeout(ax, 0.2)
        var fRaw: AnyObject?
        guard AXUIElementCopyAttributeValue(ax, kAXFocusedUIElementAttribute as CFString, &fRaw) == .success,
              let f = fRaw else { return false }
        var roleRaw: AnyObject?
        AXUIElementCopyAttributeValue(f as! AXUIElement, kAXRoleAttribute as CFString, &roleRaw)
        return (roleRaw as? String) == (kAXTextFieldRole as String)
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
        let spotlight = NSWorkspace.shared.runningApplications
            .first(where: { $0.bundleIdentifier == "com.apple.Spotlight" })
            .map { focusRole($0.processIdentifier) } ?? "not running"
        return "front=\(front) above=[\(above.joined(separator: ", "))] focus=[\(focus.joined(separator: ", "))] spotlightFocus=\(spotlight) gate=\(isActive())"
    }

    /// Роль и подроль элемента в фокусе процесса, например «AXTextField/AXSearchField».
    @MainActor
    private static func focusRole(_ pid: pid_t) -> String {
        let ax = AXUIElementCreateApplication(pid)
        AXUIElementSetMessagingTimeout(ax, 0.2)
        var fRaw: AnyObject?
        let err = AXUIElementCopyAttributeValue(ax, kAXFocusedUIElementAttribute as CFString, &fRaw)
        guard err == .success, let f = fRaw else { return "no focus (\(err.rawValue))" }
        var role: AnyObject?, subrole: AnyObject?
        AXUIElementCopyAttributeValue(f as! AXUIElement, kAXRoleAttribute as CFString, &role)
        AXUIElementCopyAttributeValue(f as! AXUIElement, kAXSubroleAttribute as CFString, &subrole)
        return "\(role as? String ?? "?")/\(subrole as? String ?? "-")"
    }
}
