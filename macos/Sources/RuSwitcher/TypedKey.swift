import Foundation

/// Одно нажатие в буфере конверсии. Для обычного локального ввода известен keyCode
/// (char == nil). Для ввода, проброшенного через удалённый стол, Apple Screen Sharing
/// шлёт keyCode 0 + сам символ — тогда char != nil, и конверсия идёт по символу,
/// а не по бесполезному keyCode 0 (именно keyCode 0 рождал «фффффф»).
struct TypedKey {
    let keyCode: UInt16
    let shift: Bool
    let caps: Bool
    var char: Character? = nil
}

/// Клавиша с shift — ключ таблиц «клавиша → символ» раскладки (3.5.0b).
struct KeyStroke: Hashable, Sendable {
    let code: UInt16
    let shift: Bool
}

/// Режет строку на куски не длиннее limit UTF-16 единиц по границам символов: один
/// CGEvent с юникод-строкой надёжно несёт около 20 единиц, а расшифровка автозамены
/// бывает до 500 знаков. Символ длиннее limit (составной эмодзи) идёт отдельным куском.
func insertChunks(_ s: String, limit: Int = 20) -> [String] {
    var out: [String] = []
    var cur = ""
    var curLen = 0
    for ch in s {
        let n = ch.utf16.count
        if curLen > 0, curLen + n > limit {
            out.append(cur); cur = ""; curLen = 0
        }
        cur.append(ch); curLen += n
    }
    if !cur.isEmpty { out.append(cur) }
    return out
}

/// Выделенная подсказка автодополнения сразу за набранным (#47): выделение непустое и
/// начинается за словом, а текст перед ним — само слово. Регистр не важен: браузер может
/// подставить регистр подсказки. AX бывает на символ позади ввода — тогда перед выделением
/// слово без последней буквы. textBefore(location, n) — n единиц UTF-16 перед location.
func inlineCompletionMatches(typed: String, location: Int, length: Int,
                             textBefore: (Int, Int) -> String?) -> Bool {
    let full = (typed as NSString).length
    guard length > 0, full > 0 else { return false }
    for n in [full, full - 1] where n > 0 && location >= n {
        let expected = (typed as NSString).substring(to: n)
        if let s = textBefore(location, n), s.caseInsensitiveCompare(expected) == .orderedSame { return true }
    }
    return false
}

/// Поправка длины стирания при смене длины слова системной автокоррекцией (#69).
func autocorrectEraseDelta(word: String, suffix: String, trailingSpaces: Int,
                           location: Int, length: Int,
                           textBefore: (Int, Int) -> String?) -> Int {
    guard length == 0, !word.isEmpty, trailingSpaces > 0 || !suffix.isEmpty, location > 0 else { return 0 }
    let maxLengthDelta = 8
    let minEditDistance = 2
    let boundaryPadding = 1
    let tailUTF16 = (suffix as NSString).length + trailingSpaces
    let windowLen = min(location, (word as NSString).length + maxLengthDelta + tailUTF16 + boundaryPadding)
    guard windowLen > tailUTF16, let window = textBefore(location, windowLen), !window.isEmpty else { return 0 }

    var slice = window[...]
    for _ in 0..<trailingSpaces {
        guard let last = slice.last, last.isWhitespace, !last.isNewline else { return 0 }
        slice = slice.dropLast()
    }
    if !suffix.isEmpty {
        guard slice.hasSuffix(suffix) else { return 0 }
        slice = slice.dropLast(suffix.count)
    }
    if slice.count >= word.count,
       String(slice.suffix(word.count)).caseInsensitiveCompare(word) == .orderedSame {
        return 0
    }

    let wordFirst = word.first
    var start = slice.endIndex
    while start > slice.startIndex {
        let prev = slice.index(before: start)
        let ch = slice[prev]
        let isWordChar = ch.isLetter || ch.isNumber || ch == "-" || ch == wordFirst
            || ((ch == "'" || ch == "’") && prev > slice.startIndex && slice[slice.index(before: prev)].isLetter)
        guard isWordChar else { break }
        start = prev
    }
    if start == slice.startIndex && windowLen < location { return 0 }

    let screenWord = slice[start...]
    let delta = screenWord.count - word.count
    guard !screenWord.isEmpty, delta != 0, abs(delta) <= maxLengthDelta else { return 0 }
    let maxDistance = max(minEditDistance, (max(word.count, screenWord.count) + 1) / 2)
    guard levenshteinDistance(word.lowercased(), String(screenWord).lowercased()) <= maxDistance else { return 0 }
    return delta
}

private func levenshteinDistance(_ a: String, _ b: String) -> Int {
    let s = Array(a), t = Array(b)
    if s.isEmpty { return t.count }
    if t.isEmpty { return s.count }
    var prev = Array(0...t.count)
    var cur = [Int](repeating: 0, count: t.count + 1)
    for i in 1...s.count {
        cur[0] = i
        for j in 1...t.count {
            let cost = s[i - 1] == t[j - 1] ? 0 : 1
            cur[j] = min(prev[j] + 1, cur[j - 1] + 1, prev[j - 1] + cost)
        }
        swap(&prev, &cur)
    }
    return prev[t.count]
}
