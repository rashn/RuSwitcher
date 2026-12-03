import Foundation

/// Виртуальные коды клавиш (macOS virtual key codes), используемые при разборе
/// ввода и симуляции нажатий. Раньше были разбросаны по коду «магическими» числами.
enum KC {
    static let letterA: UInt16 = 0   // Cmd+A — выделить всё
    static let letterC: UInt16 = 8   // Cmd+C — копировать
    static let letterV: UInt16 = 9   // Cmd+V — вставить
    static let enter: UInt16 = 36
    static let keypadEnter: UInt16 = 76   // Enter на цифровом блоке
    static let tab: UInt16 = 48
    static let space: UInt16 = 49
    static let backspace: UInt16 = 51
    static let forwardDelete: UInt16 = 117   // Delete вперёд (fn+Backspace)
    static let left: UInt16 = 123
    static let right: UInt16 = 124
    static let down: UInt16 = 125
    static let up: UInt16 = 126

    // Модификаторы (для конфигурируемого триггера; различаем лево/право)
    static let rightCommand: UInt16 = 54
    static let leftCommand: UInt16 = 55
    static let leftShift: UInt16 = 56
    static let capsLock: UInt16 = 57
    static let leftOption: UInt16 = 58
    static let leftControl: UInt16 = 59
    static let rightShift: UInt16 = 60
    static let rightOption: UInt16 = 61
    static let rightControl: UInt16 = 62
    static let function: UInt16 = 63   // Fn / 🌐 на клавиатурах Apple
    static let globeKeyDown: UInt16 = 179   // keyDown Глобуса на части клавиатур
}
