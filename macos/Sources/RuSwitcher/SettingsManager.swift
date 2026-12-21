import Foundation
import ServiceManagement

/// Централизованное хранение настроек через UserDefaults
/// Настройки приложения. Свойства thread-safe через UserDefaults.
final class SettingsManager: @unchecked Sendable {
    static let shared = SettingsManager()

    private let defaults = UserDefaults.standard

    private enum Keys {
        static let autoSwitch = "com.ruswitcher.autoSwitch"
        static let layout1ID = "com.ruswitcher.layout1ID"
        static let layout2ID = "com.ruswitcher.layout2ID"
        static let debugLog = "com.ruswitcher.debugLog"
        static let skippedVersion = "com.ruswitcher.skippedVersion"
        static let lastUpdateCheck = "com.ruswitcher.lastUpdateCheck"
        static let launchAtLogin = "com.ruswitcher.launchAtLogin"
        static let checkUpdatesEnabled = "com.ruswitcher.checkUpdatesEnabled"
        static let betaChannelEnabled = "com.ruswitcher.betaChannelEnabled"
        static let interfaceLanguage = "com.ruswitcher.interfaceLanguage"
        static let permissionsWereGranted = "com.ruswitcher.permissionsWereGranted"
        static let permissionsPrompted = "com.ruswitcher.permissionsPrompted"
        static let launchAtLoginAsked = "com.ruswitcher.launchAtLoginAsked"
        static let perAppLayout = "com.ruswitcher.perAppLayout"
        static let triggerKey = "com.ruswitcher.triggerKey"
        static let triggerRightOnly = "com.ruswitcher.triggerRightOnly"
        static let triggerDoubleTap = "com.ruswitcher.triggerDoubleTap"
        static let switchHotkey = "com.ruswitcher.switchHotkey"
        static let switchDoubleTap = "com.ruswitcher.switchDoubleTap"
        static let switchRightOnly = "com.ruswitcher.switchRightOnly"
        static let caseHotkey = "com.ruswitcher.caseHotkey"       // issue #29
        static let caseDoubleTap = "com.ruswitcher.caseDoubleTap"
        static let caseRightOnly = "com.ruswitcher.caseRightOnly"
        // 3.5: сторона «только левая» (правая — прежние *RightOnly) и новые хоткеи
        static let triggerLeftOnly = "com.ruswitcher.triggerLeftOnly"
        static let switchLeftOnly = "com.ruswitcher.switchLeftOnly"
        static let caseLeftOnly = "com.ruswitcher.caseLeftOnly"
        static func hotkeyKey(_ slot: String) -> String { "com.ruswitcher.hotkey.\(slot).key" }
        static func hotkeySide(_ slot: String) -> String { "com.ruswitcher.hotkey.\(slot).side" }
        static func hotkeyDouble(_ slot: String) -> String { "com.ruswitcher.hotkey.\(slot).double" }
        static let autoConvert = "com.ruswitcher.autoConvert"
        static let smartConversion = "com.ruswitcher.smartConversion"
        static let convertByText = "com.ruswitcher.convertByText"
        static let convertWholeLine = "com.ruswitcher.convertWholeLine"
        static let remoteDesktopMode = "com.ruswitcher.remoteDesktopMode"
        static let showRemoteDesktopBeta = "com.ruswitcher.showRemoteDesktopBeta"
        static let autoConvertOffered = "com.ruswitcher.autoConvertOffered"
        static let lastWhatsNewVersion = "com.ruswitcher.lastWhatsNewVersion"
        static let lastBetaNotesShown = "com.ruswitcher.lastBetaNotesShown"
        static let liveActivityNoticeShown = "com.ruswitcher.liveActivityNoticeShown"
        static let keySound = "com.ruswitcher.keySound"
        static let caretFlag = "com.ruswitcher.caretFlag"
        static let secureInputNotice = "com.ruswitcher.secureInputNotice"
        static let hideMenuBarIcon = "com.ruswitcher.hideMenuBarIcon"
        static let frequencyPacks = "com.ruswitcher.frequencyPacks"
        static let flagSize = "com.ruswitcher.flagSize"
        static let frequencyPacksOffered = "com.ruswitcher.frequencyPacksOffered"
        static let frequencyPacksChecked = "com.ruswitcher.frequencyPacksChecked"
        static let monochromeIcon = "com.ruswitcher.monochromeIcon"
        static let deniedAppsAdded = "com.ruswitcher.deniedAppsAdded"
        static let deniedAppsRemoved = "com.ruswitcher.deniedAppsRemoved"
        static let deniedWords = "com.ruswitcher.deniedWords"
        static let alwaysConvertWords = "com.ruswitcher.alwaysConvertWords"
        // 3.5.0b: конвейер конца слова
        static let wordEndOnSpace = "com.ruswitcher.wordEnd.space"
        static let wordEndOnEnter = "com.ruswitcher.wordEnd.enter"
        static let wordEndOnTab = "com.ruswitcher.wordEnd.tab"
        static let fixTwoCaps = "com.ruswitcher.fixTwoCaps"
        static let fixTypos = "com.ruswitcher.fixTypos"
        static let learnPromptOff = "com.ruswitcher.learnPromptOff"
        static let abbreviations = "com.ruswitcher.abbreviations"
    }

    private init() {}

    // MARK: - Properties

    var autoSwitchEnabled: Bool {
        get { defaults.object(forKey: Keys.autoSwitch) as? Bool ?? true }
        set { defaults.set(newValue, forKey: Keys.autoSwitch) }
    }

    /// ID первой раскладки (пустая строка = авто-определение)
    var layout1ID: String {
        get { defaults.string(forKey: Keys.layout1ID) ?? "" }
        set { defaults.set(newValue, forKey: Keys.layout1ID) }
    }

    /// ID второй раскладки (пустая строка = авто-определение)
    var layout2ID: String {
        get { defaults.string(forKey: Keys.layout2ID) ?? "" }
        set { defaults.set(newValue, forKey: Keys.layout2ID) }
    }

    var debugLogEnabled: Bool {
        get { defaults.bool(forKey: Keys.debugLog) }
        set { defaults.set(newValue, forKey: Keys.debugLog) }
    }

    var skippedVersion: String {
        get { defaults.string(forKey: Keys.skippedVersion) ?? "" }
        set { defaults.set(newValue, forKey: Keys.skippedVersion) }
    }

    var lastUpdateCheck: Date? {
        get { defaults.object(forKey: Keys.lastUpdateCheck) as? Date }
        set { defaults.set(newValue, forKey: Keys.lastUpdateCheck) }
    }

    var launchAtLogin: Bool {
        get { defaults.object(forKey: Keys.launchAtLogin) as? Bool ?? false }
        set {
            defaults.set(newValue, forKey: Keys.launchAtLogin)
            let enabled = newValue
            DispatchQueue.main.async {
                self.doUpdateLoginItem(enabled: enabled)
            }
        }
    }

    /// Авто-проверка обновлений при запуске (дефолт: включено).
    /// На ручную проверку через меню не влияет.
    var checkUpdatesEnabled: Bool {
        get { defaults.object(forKey: Keys.checkUpdatesEnabled) as? Bool ?? true }
        set { defaults.set(newValue, forKey: Keys.checkUpdatesEnabled) }
    }

    /// Канал бета-версий: когда включён, авто-проверка обновлений также смотрит фид
    /// пред-релизов (version-beta.json) и предлагает более свежую бету. По умолчанию
    /// ВЫКЛ — обычные пользователи получают только стабильные релизы.
    var betaChannelEnabled: Bool {
        get { defaults.bool(forKey: Keys.betaChannelEnabled) }
        set { defaults.set(newValue, forKey: Keys.betaChannelEnabled) }
    }

    /// Язык интерфейса (пустая строка = авто-определение по системе)
    var interfaceLanguage: String {
        get { defaults.string(forKey: Keys.interfaceLanguage) ?? "" }
        set {
            defaults.set(newValue, forKey: Keys.interfaceLanguage)
            L10n.reloadLanguage()
        }
    }

    /// Флаг: разрешения были ранее выданы (для определения сброса после обновления)
    /// Системный запрос разрешений уже показывали: второй раз macOS его не покажет.
    var permissionsPrompted: Bool {
        get { defaults.bool(forKey: Keys.permissionsPrompted) }
        set { defaults.set(newValue, forKey: Keys.permissionsPrompted) }
    }

    var permissionsWereGranted: Bool {
        get { defaults.bool(forKey: Keys.permissionsWereGranted) }
        set { defaults.set(newValue, forKey: Keys.permissionsWereGranted) }
    }

    var launchAtLoginAsked: Bool {
        get { defaults.bool(forKey: Keys.launchAtLoginAsked) }
        set { defaults.set(newValue, forKey: Keys.launchAtLoginAsked) }
    }

    var perAppLayout: Bool {
        get { defaults.bool(forKey: Keys.perAppLayout) }
        set { defaults.set(newValue, forKey: Keys.perAppLayout) }
    }

    // MARK: - Триггер конвертации

    /// Клавиша-триггер: "option" | "command" | "control" | "shift" | "capsLock".
    /// Дефолт — option (как было до 2.3, поведение не меняется).
    var triggerKey: String {
        get { defaults.string(forKey: Keys.triggerKey) ?? "option" }
        set { defaults.set(newValue, forKey: Keys.triggerKey) }
    }

    /// Реагировать только на правую клавишу модификатора (для option/command/control/shift).
    var triggerRightOnly: Bool {
        get { defaults.bool(forKey: Keys.triggerRightOnly) }
        set { defaults.set(newValue, forKey: Keys.triggerRightOnly) }
    }

    /// Двойной тап вместо одиночного.
    var triggerDoubleTap: Bool {
        get { defaults.bool(forKey: Keys.triggerDoubleTap) }
        set { defaults.set(newValue, forKey: Keys.triggerDoubleTap) }
    }

    /// issue #14: отдельный хоткей «просто переключить раскладку» (без конверсии) —
    /// в т.ч. модификаторные комбо (Ctrl+Shift), которые системно назначить нельзя.
    /// Кодировка как у triggerKey; пустая строка — выключен (дефолт).
    var switchHotkey: String {
        get { defaults.string(forKey: Keys.switchHotkey) ?? "" }
        set { defaults.set(newValue, forKey: Keys.switchHotkey) }
    }

    /// issue #14: смена раскладки по ДВОЙНОМУ тапу хоткея (зеркало triggerDoubleTap).
    var switchDoubleTap: Bool {
        get { defaults.bool(forKey: Keys.switchDoubleTap) }
        set { defaults.set(newValue, forKey: Keys.switchDoubleTap) }
    }

    /// issue #14: реагировать только на ПРАВУЮ клавишу хоткея (зеркало triggerRightOnly).
    /// Действует лишь для одиночных модификаторов; для комбо сторона не различается.
    var switchRightOnly: Bool {
        get { defaults.bool(forKey: Keys.switchRightOnly) }
        set { defaults.set(newValue, forKey: Keys.switchRightOnly) }
    }

    /// issue #29: хоткей смены регистра (кодировка как triggerKey; пустая строка — выключен, дефолт).
    var caseHotkey: String {
        get { defaults.string(forKey: Keys.caseHotkey) ?? "" }
        set { defaults.set(newValue, forKey: Keys.caseHotkey) }
    }
    var caseDoubleTap: Bool {
        get { defaults.bool(forKey: Keys.caseDoubleTap) }
        set { defaults.set(newValue, forKey: Keys.caseDoubleTap) }
    }
    var caseRightOnly: Bool {
        get { defaults.bool(forKey: Keys.caseRightOnly) }
        set { defaults.set(newValue, forKey: Keys.caseRightOnly) }
    }

    /// Все хоткеи одним способом (3.5). Триггер, смена раскладки и регистр живут в прежних
    /// ключах (обратная совместимость), новые — в com.ruswitcher.hotkey.<слот>.*.
    func hotkey(_ slot: HotkeySlot) -> HotkeySetting {
        func side(right: Bool, left: String) -> HotkeySide {
            right ? .right : (defaults.bool(forKey: left) ? .left : .any)
        }
        switch slot {
        case .trigger:
            return HotkeySetting(key: triggerKey, side: side(right: triggerRightOnly, left: Keys.triggerLeftOnly), doubleTap: triggerDoubleTap)
        case .switchLayout:
            return HotkeySetting(key: switchHotkey, side: side(right: switchRightOnly, left: Keys.switchLeftOnly), doubleTap: switchDoubleTap)
        case .changeCase:
            return HotkeySetting(key: caseHotkey, side: side(right: caseRightOnly, left: Keys.caseLeftOnly), doubleTap: caseDoubleTap)
        case .layout1, .layout2, .addException:
            let id = slot.rawValue
            return HotkeySetting(key: defaults.string(forKey: Keys.hotkeyKey(id)) ?? "",
                                 side: HotkeySide(rawValue: defaults.string(forKey: Keys.hotkeySide(id)) ?? "") ?? .any,
                                 doubleTap: defaults.bool(forKey: Keys.hotkeyDouble(id)))
        }
    }

    func setHotkey(_ slot: HotkeySlot, _ value: HotkeySetting) {
        switch slot {
        case .trigger:
            triggerKey = value.key.isEmpty ? "option" : value.key
            triggerRightOnly = value.side == .right
            defaults.set(value.side == .left, forKey: Keys.triggerLeftOnly)
            triggerDoubleTap = value.doubleTap
        case .switchLayout:
            switchHotkey = value.key
            switchRightOnly = value.side == .right
            defaults.set(value.side == .left, forKey: Keys.switchLeftOnly)
            switchDoubleTap = value.doubleTap
        case .changeCase:
            caseHotkey = value.key
            caseRightOnly = value.side == .right
            defaults.set(value.side == .left, forKey: Keys.caseLeftOnly)
            caseDoubleTap = value.doubleTap
        case .layout1, .layout2, .addException:
            let id = slot.rawValue
            defaults.set(value.key, forKey: Keys.hotkeyKey(id))
            defaults.set(value.side.rawValue, forKey: Keys.hotkeySide(id))
            defaults.set(value.doubleTap, forKey: Keys.hotkeyDouble(id))
        }
    }

    /// Caps Lock как триггер требует consume-tap (чтобы подавить переключение регистра).
    var triggerIsCapsLock: Bool { triggerKey == "capsLock" }

    /// Автоматическая конвертация «на лету» (детект неправильной раскладки на границе
    /// слова). Отдельный флаг от autoSwitchEnabled (тот гейтит РУЧНОЙ триггер).
    /// По умолчанию ВЫКЛ — точность важнее, не делаем ничего без явного включения.
    var autoConvert: Bool {
        get { defaults.bool(forKey: Keys.autoConvert) }
        set { defaults.set(newValue, forKey: Keys.autoConvert) }
    }

    /// issue #22 (вариант B): умная по-словная конверсия выделения — флипаем только слова не в
    /// той раскладке, а верный текст оставляем («iPhone стоит»). По умолчанию ВКЛ. Выключено —
    /// старое одностороннее поведение (всё выделение в одну сторону по текущей раскладке).
    var smartConversion: Bool {
        get { defaults.object(forKey: Keys.smartConversion) == nil ? true : defaults.bool(forKey: Keys.smartConversion) }
        set { defaults.set(newValue, forKey: Keys.smartConversion) }
    }

    /// issue #22 (вариант A): ручной триггер конвертирует ПО ТЕКСТУ — тотальный флип обеих
    /// письменностей (латиница↔кириллица) вместо направления по активной раскладке. Полезно
    /// для mixed-мусора, но переворачивает и намеренный второй язык. По умолчанию ВЫКЛ.
    /// Перебивает «Умную конверсию».
    var convertByText: Bool {
        get { defaults.bool(forKey: Keys.convertByText) }
        set { defaults.set(newValue, forKey: Keys.convertByText) }
    }

    /// issue #24: триггер конвертирует ВСЮ строку (от курсора до начала строки), а не только
    /// последнее слово — сам выделяет строку (без мыши) и прогоняет через умную конверсию.
    /// Удобно в терминале и когда набрал несколько слов не в той раскладке. По умолчанию ВЫКЛ.
    var convertWholeLine: Bool {
        get { defaults.bool(forKey: Keys.convertWholeLine) }
        set { defaults.set(newValue, forKey: Keys.convertWholeLine) }
    }

    /// issue #10: показывать флаг раскладки у текстовой каретки (бета). По умолчанию ВЫКЛ.
    /// issue #27: показывать неактивирующую подсказку, когда защищённый ввод ставит на паузу.
    /// По умолчанию включено; можно отключить тем, кому она мешает.
    var secureInputNoticeEnabled: Bool {
        get { defaults.object(forKey: Keys.secureInputNotice) as? Bool ?? true }
        set { defaults.set(newValue, forKey: Keys.secureInputNotice) }
    }

    /// Полностью скрыть иконку из меню-бара (запрос пользователя: «значок мозолит глаз»).
    /// По умолчанию ВЫКЛ. Путь назад — повторный запуск приложения: reopen-обработчик
    /// открывает Настройки (см. applicationShouldHandleReopen). Аварийный сброс:
    /// defaults delete com.ruswitcher.app com.ruswitcher.hideMenuBarIcon
    var hideMenuBarIcon: Bool {
        get { defaults.bool(forKey: Keys.hideMenuBarIcon) }
        set { defaults.set(newValue, forKey: Keys.hideMenuBarIcon) }
    }

    /// Размер флага в меню-баре, pt (0 — системный). Идея из форка landco-debug.
    /// Без выбора — 18: системный флаг мельче соседних значков (#36). Явный выбор, в том
    /// числе «Стандартный», сохраняется.
    static let flagSizes = [0, 16, 18, 20]
    var flagSize: Int {
        get {
            guard defaults.object(forKey: Keys.flagSize) != nil else { return 18 }
            let v = defaults.integer(forKey: Keys.flagSize)
            return Self.flagSizes.contains(v) ? v : 0
        }
        set { defaults.set(newValue, forKey: Keys.flagSize) }
    }

    /// Скачиваемые частотные словари для автоконверсии (3.5). По умолчанию ВЫКЛ.
    var frequencyPacks: Bool {
        get { defaults.bool(forKey: Keys.frequencyPacks) }
        set { defaults.set(newValue, forKey: Keys.frequencyPacks) }
    }

    /// Разовое предложение скачать словари уже показывали (ответ «Позже» тоже считается).
    var frequencyPacksOffered: Bool {
        get { defaults.bool(forKey: Keys.frequencyPacksOffered) }
        set { defaults.set(newValue, forKey: Keys.frequencyPacksOffered) }
    }

    /// Когда последний раз сверяли паки с манифестом (обновления словарей).
    var frequencyPacksChecked: Date? {
        get { defaults.object(forKey: Keys.frequencyPacksChecked) as? Date }
        set { defaults.set(newValue, forKey: Keys.frequencyPacksChecked) }
    }

    var caretFlag: Bool {
        get { defaults.bool(forKey: Keys.caretFlag) }
        set { defaults.set(newValue, forKey: Keys.caretFlag) }
    }

    /// Режим работы через удалённый рабочий стол (Apple Screen Sharing и т.п.).
    /// При включении: tap поднимается на session-уровень (видит проброшенные
    /// нажатия), и инстанс «уступает удалёнке», если в фокусе клиент удалёнки.
    var remoteDesktopMode: Bool {
        get { defaults.bool(forKey: Keys.remoteDesktopMode) }
        set { defaults.set(newValue, forKey: Keys.remoteDesktopMode) }
    }

    /// Показывать ли тумблер «Режим удалённого стола» (видимая бета в 2.5). По умолчанию
    /// ВКЛючён; спрятать можно явно: `defaults write com.ruswitcher.app com.ruswitcher.showRemoteDesktopBeta -bool NO`.
    var showRemoteDesktopBeta: Bool {
        get {
            // Нет записи в defaults → считаем включённым (дефолт ON для 2.5).
            if defaults.object(forKey: Keys.showRemoteDesktopBeta) == nil { return true }
            return defaults.bool(forKey: Keys.showRemoteDesktopBeta)
        }
        set { defaults.set(newValue, forKey: Keys.showRemoteDesktopBeta) }
    }

    /// Последняя версия, для которой показали окно «Что нового». Пусто = ещё не показывали.
    var lastWhatsNewVersion: String {
        get { defaults.string(forKey: Keys.lastWhatsNewVersion) ?? "" }
        set { defaults.set(newValue, forKey: Keys.lastWhatsNewVersion) }
    }

    /// Последняя бета-версия, для которой показали окно «Что нового в бете» (отдельная
    /// витрина беты — текст берётся из notes бета-фида, не из локализованного whatsnew.body).
    var lastBetaNotesShown: String {
        get { defaults.string(forKey: Keys.lastBetaNotesShown) ?? "" }
        set { defaults.set(newValue, forKey: Keys.lastBetaNotesShown) }
    }

    /// macOS 27.3: окно про значок «программа управляет другой программой» показано (#62).
    var liveActivityNoticeShown: Bool {
        get { defaults.bool(forKey: Keys.liveActivityNoticeShown) }
        set { defaults.set(newValue, forKey: Keys.liveActivityNoticeShown) }
    }

    /// Предлагали ли уже автозамену при первом запуске (онбординг показывается один раз).
    var autoConvertOffered: Bool {
        get { defaults.bool(forKey: Keys.autoConvertOffered) }
        set { defaults.set(newValue, forKey: Keys.autoConvertOffered) }
    }

    /// issue #7: звук раскладки на первой букве после смены раскладки. По умолчанию OFF.
    var keySound: Bool {
        get { defaults.bool(forKey: Keys.keySound) }
        set { defaults.set(newValue, forKey: Keys.keySound) }
    }

    /// Иконка меню-бара в системном стиле: монохромная плашка «РУ/EN» (template)
    /// вместо цветного флага-эмодзи. По умолчанию OFF — флаг привычнее.
    var monochromeIcon: Bool {
        get { defaults.bool(forKey: Keys.monochromeIcon) }
        set { defaults.set(newValue, forKey: Keys.monochromeIcon) }
    }

    /// Приложения, где авто-конверсия выключена. Эффективный список = дефолты минус
    /// явно удалённые пользователем плюс явно добавленные. Так новые дефолты из будущих
    /// версий подхватываются автоматически, а правки пользователя сохраняются.
    var deniedApps: [String] {
        get {
            let removed = Set(defaults.stringArray(forKey: Keys.deniedAppsRemoved) ?? [])
            let added = defaults.stringArray(forKey: Keys.deniedAppsAdded) ?? []
            var result = AutoSwitchPolicy.defaultDeniedApps.filter { !removed.contains($0) }
            for a in added where !result.contains(a) { result.append(a) }
            return result
        }
        set {
            let defaultsSet = Set(AutoSwitchPolicy.defaultDeniedApps)
            let newSet = Set(newValue)
            let removed = AutoSwitchPolicy.defaultDeniedApps.filter { !newSet.contains($0) }
            let added = newValue.filter { !defaultsSet.contains($0) }
            defaults.set(removed, forKey: Keys.deniedAppsRemoved)
            defaults.set(added, forKey: Keys.deniedAppsAdded)
        }
    }

    /// Слова, которые авто-конверсия никогда не трогает.
    var deniedWords: [String] {
        get { defaults.stringArray(forKey: Keys.deniedWords) ?? [] }
        set { defaults.set(newValue, forKey: Keys.deniedWords) }
    }
    var deniedWordsSet: Set<String> { Set(deniedWords.map { $0.lowercased() }) }

    /// Слова, которые авто-конверсия переключает всегда (даже если их нет в словаре).
    var alwaysConvertWords: [String] {
        get { defaults.stringArray(forKey: Keys.alwaysConvertWords) ?? [] }
        set { defaults.set(newValue, forKey: Keys.alwaysConvertWords) }
    }
    var alwaysConvertWordsSet: Set<String> { Set(alwaysConvertWords.map { $0.lowercased() }) }

    // MARK: - 3.5.0b: конвейер конца слова

    /// На каких клавишах срабатывает конвейер (автоконверсия, автозамена, правка).
    /// Пробел — по умолчанию ВКЛ (как было), Enter/Tab — ВЫКЛ: Enter в мессенджере
    /// сразу отправляет сообщение вместе с исправленным словом.
    var wordEndOnSpace: Bool {
        get { defaults.object(forKey: Keys.wordEndOnSpace) as? Bool ?? true }
        set { defaults.set(newValue, forKey: Keys.wordEndOnSpace) }
    }
    var wordEndOnEnter: Bool {
        get { defaults.bool(forKey: Keys.wordEndOnEnter) }
        set { defaults.set(newValue, forKey: Keys.wordEndOnEnter) }
    }
    var wordEndOnTab: Bool {
        get { defaults.bool(forKey: Keys.wordEndOnTab) }
        set { defaults.set(newValue, forKey: Keys.wordEndOnTab) }
    }

    /// «КОгда» → «Когда». По умолчанию ВЫКЛ.
    var fixTwoCaps: Bool {
        get { defaults.bool(forKey: Keys.fixTwoCaps) }
        set { defaults.set(newValue, forKey: Keys.fixTwoCaps) }
    }

    /// Опечатка одной соседней клавишей и «1ю8» → «1.8». По умолчанию ВЫКЛ.
    var fixTypos: Bool {
        get { defaults.bool(forKey: Keys.fixTypos) }
        set { defaults.set(newValue, forKey: Keys.fixTypos) }
    }

    /// #65: спрашивать «Всегда оставлять без замены?» после отмены автоконвертации. Хранится
    /// отрицанием, чтобы у всех, кто не трогал настройку, вопрос остался включённым.
    var learnPromptEnabled: Bool {
        get { !defaults.bool(forKey: Keys.learnPromptOff) }
        set { defaults.set(!newValue, forKey: Keys.learnPromptOff) }
    }

    /// Автозамена «сокращение → текст». Хранится массивом словарей; при записи чистится.
    var abbreviations: [Abbreviation] {
        get {
            let raw = defaults.array(forKey: Keys.abbreviations) as? [[String: String]] ?? []
            return raw.compactMap { d in
                guard let s = d["short"], let f = d["full"] else { return nil }
                return Abbreviation(short: s, full: f)
            }
        }
        set {
            defaults.set(Abbreviations.sanitize(newValue).map { ["short": $0.short, "full": $0.full] },
                         forKey: Keys.abbreviations)
        }
    }

    /// Конвейер нужен, если включено хоть что-то из его шагов.
    var wordEndPipelineActive: Bool {
        autoConvert || fixTwoCaps || fixTypos || !abbreviations.isEmpty
    }

    var donateURL: String { "https://boosty.to/ruswitcher" }
    var contactEmail: String { "xrashid@gmail.com" }

    // MARK: - GitHub coordinates (единственный источник — чтобы при переименовании
    // репозитория правка была в одном месте)
    static let githubOwner = "rashn"
    static let githubRepo = "RuSwitcher"
    static var githubURL: String { "https://github.com/\(githubOwner)/\(githubRepo)" }
    /// Сайт проекта. Правило то же, по которому сайт сам выбирает язык по системе: русский,
    /// украинский, белорусский и страны СНГ (по языку интерфейса или по региону системы) ведут
    /// на русскую версию, все остальные — на английскую. Грузия из СНГ вышла.
    static let websiteURL = "https://ruswitcher.app"
    private static let russianSiteLanguages: Set<String> = ["ru", "uk", "be", "kk", "ky", "uz", "tg", "tk", "az", "hy"]
    private static let cisRegions: Set<String> = ["RU", "BY", "KZ", "KG", "UZ", "TJ", "TM", "AZ", "AM", "MD"]
    /// Ссылка на страницу сайта с UTM-метками места в программе (menu, about, updater, share…):
    /// по ним в Метрике видно, откуда пришёл человек. Метка уходит только при переходе
    /// по ссылке, которую человек открыл сам, — программа по-прежнему ничего не отправляет.
    /// URL собирается из константы, а не из сетевого фида (апдейтер фиду не доверяет).
    static func websiteLink(_ page: String = "", source: String = "app", medium: String) -> URL? {
        let region = Locale.current.region?.identifier ?? ""
        let russian = russianSiteLanguages.contains(L10n.languageCode) || cisRegions.contains(region)
        var comps = URLComponents(string: websiteURL + (russian ? "/" : "/en/") + (page.isEmpty ? "" : page + "/"))
        comps?.queryItems = [URLQueryItem(name: "utm_source", value: source),
                             URLQueryItem(name: "utm_medium", value: medium)]
        return comps?.url
    }
    /// Email для «Связаться с разработчиком» (mailto с предзаполнением). Пусто → кнопка
    /// открывает GitHub Issues как фолбэк.
    static let contactEmail = "r@nasibulin.ru"
    /// Telegram-чат поддержки (t.me/…). Пусто → пункт меню скрыт. Инвайт-ссылка группы
    /// обсуждения канала @RuSwitcher (её можно отозвать в настройках группы — тогда обновить).
    static let telegramChatURL = "https://t.me/+rmD9Dc8USZlkYjEy"
    /// Team ID (Apple Developer), которым подписаны релизы. Используется для
    /// пиннинга подписи при авто-обновлении.
    static let developerTeamID = "9GEWCZ59HK"
    static func releaseDMGURL(version: String) -> String {
        "\(githubURL)/releases/download/v\(version)/\(githubRepo)-\(version).dmg"
    }

    // MARK: - Login Item

    private func doUpdateLoginItem(enabled: Bool) {
        let service = SMAppService.mainApp
        do {
            if enabled {
                try service.register()
                rslog("Login item registered")
            } else {
                try service.unregister()
                rslog("Login item unregistered")
            }
        } catch {
            rslog("Login item error: \(error)")
        }
    }

    /// Текущий статус автозапуска (может отличаться от настройки)
    var loginItemStatus: SMAppService.Status {
        SMAppService.mainApp.status
    }
}
