import AppKit
import Carbon
import IOKit

/// Проверка слов по системному словарю (NSSpellChecker) — локально, без зависимостей,
/// без сети и без бандла данных. ~0.1мс на проверку, 40+ языков.
enum Dict {
    @MainActor private static let checker = NSSpellChecker.shared
    /// Кэш списка словарей: availableLanguages ходит в AppleSpell — не дёргаем на каждое слово.
    @MainActor private static var cachedLanguages: [String]?

    @MainActor static func isAvailable(_ lang: String) -> Bool {
        let two = String(lang.prefix(2))
        return FrequencyPacks.pack(for: two) != nil || languages().contains { String($0.prefix(2)) == two }
    }

    /// Вердикт пробы, когда получен (systemUptime) и сколько раз подтверждён. «Слепой»
    /// перепроверяется через минуту, пока не подтвердится дважды: при входе AppleSpell отвечает
    /// с тайм-аутами, и ошибочное «слепой» у ru/en выключало бы автоконвертацию до перезапуска
    /// (#66). «Не слепой» достоверен: его даёт только живая служба.
    @MainActor private static var blindCache: [String: (blind: Bool, at: TimeInterval, confirmed: Int)] = [:]
    /// Служба не ответила на контрольный запрос — до этого момента её не дёргаем (тайм-ауты
    /// не должны повторяться на каждом слове), а решения автоконвертации не принимаем.
    @MainActor private static var probeRetryAt = -TimeInterval.infinity

    /// Служба проверки отвечает и список словарей известен. Пока нет — любая проверка «слово»,
    /// и автоконвертация решать не должна (#66: перебой AppleSpell при входе в систему).
    @MainActor static var serviceReady: Bool {
        !languages().isEmpty && ProcessInfo.processInfo.systemUptime >= probeRetryAt
    }

    /// Слепой словарь: системная проверка принимает как слово любую строку своей
    /// письменности. На macOS 27 так у иврита, греческого, польского, чешского, венгерского,
    /// румынского и ещё десятка языков: язык числится в availableLanguages, а словаря нет.
    /// Проверяем бессмыслицей, набранной в раскладке этого языка (DynamicKeyMapping.gibberish):
    /// настоящий словарь её отвергает. Пока ответа нет, язык считаем слепым — это осторожная
    /// сторона: в него не конвертируем и правки слова не делаем.
    /// false, если языка нет в текущей паре (пробу не из чего набрать).
    @MainActor static func isBlind(_ lang: String) -> Bool {
        let two = String(lang.lowercased().prefix(2))
        let now = ProcessInfo.processInfo.systemUptime
        let cached = blindCache[two]
        if let cached, !(cached.blind && cached.confirmed < 2 && now - cached.at > 60) { return cached.blind }
        guard now >= probeRetryAt else { return cached?.blind ?? true }
        // Список словарей ещё не пришёл (служба не ответила) — решать не из чего, не кэшируем.
        let langs = languages()
        guard !langs.isEmpty else { return cached?.blind ?? true }
        // Языка нет в списке словарей совсем (казахский, белорусский, грузинский, армянский…):
        // NSSpellChecker принимает для него что угодно, но это не «слепой» словарь, а его
        // отсутствие, и decide давно обрабатывает его односторонней проверкой. Слепым
        // посчитать нельзя: пропала бы конверсия из этих раскладок.
        guard langs.contains(where: { String($0.prefix(2)) == two }) else {
            blindCache[two] = (false, now, 0)
            return false
        }
        guard let probe = DynamicKeyMapping.gibberish(forLang: two) else { return cached?.blind ?? false }
        // Служба, которая не ответила (тайм-аут), считает словом всё подряд. Поэтому проба
        // стоит между двумя контрольными запросами: английский словарь настоящий и бессмыслицу
        // отвергает, только если служба жива. Ожила или упала посередине — вердикту не верим.
        // Английская бессмыслица — та же проба для en, поэтому для en хватает одного запроса.
        let control = "zxjvzkxj"
        func serviceAlive() -> Bool { !isValidWord(control, lang: "en") }
        guard serviceAlive() else { return postpone(two, cached) }
        // Тайм-аут на самой пробе, когда английский уже отвечает (словарь языка ещё грузится),
        // тоже даёт «слово». Такой ответ приходит медленно, а настоящий слепой словарь отвечает за
        // миллисекунды: медленное «слово» не засчитываем, иначе ru мог стать слепым навсегда.
        let started = ProcessInfo.processInfo.systemUptime
        let blind = two == "en" ? false : isValidWord(probe, lang: two)
        let slow = ProcessInfo.processInfo.systemUptime - started > 0.3
        if blind { guard !slow, serviceAlive() else { return postpone(two, cached) } }
        let confirmed = blind && cached?.blind == true ? (cached?.confirmed ?? 0) + 1 : 0
        blindCache[two] = (blind, ProcessInfo.processInfo.systemUptime, confirmed)
        if cached?.blind != blind { rslog("dict: \(two) blind=\(blind)") }
        return blind
    }

    @MainActor private static func postpone(_ two: String,
                                            _ cached: (blind: Bool, at: TimeInterval, confirmed: Int)?) -> Bool {
        probeRetryAt = ProcessInfo.processInfo.systemUptime + 10   // после ожидания ответа службы
        rslog("dict: spell checker not answering, blind check for \(two) postponed")
        return cached?.blind ?? true
    }

    /// Когда последний раз спрашивали список словарей (systemUptime).
    @MainActor private static var languagesAskedAt = -TimeInterval.infinity
    /// Сколько раз подряд пришёл непустой список без английского.
    @MainActor private static var listsWithoutEnglish = 0

    @MainActor private static func languages() -> [String] {
        if let cached = cachedLanguages { return cached }
        // Пустой список — служба не ответила (тайм-аут при входе в систему, #66). Не запоминаем:
        // иначе ru и en до перезапуска считались бы недоступными и автоконвертация молчала бы.
        // Неполный тоже: английский словарь есть в любой macOS. Переспрашиваем не чаще раза в 5 с.
        guard ProcessInfo.processInfo.systemUptime - languagesAskedAt >= 5 else { return [] }
        let langs = checker.availableLanguages
        languagesAskedAt = ProcessInfo.processInfo.systemUptime   // после ответа: тайм-аут не съедает паузу
        // Непустой список без английского минуту подряд — так эта система устроена, берём как есть.
        if !langs.isEmpty { listsWithoutEnglish += 1 }
        if langs.contains(where: { $0.hasPrefix("en") }) || listsWithoutEnglish >= 12 {
            cachedLanguages = langs
            return langs
        }
        rslog("dict: spell-check language list not ready (\(langs.count)), will ask again")
        return []
    }

    /// Прогрев: первое обращение к NSSpellChecker поднимает XPC-процесс AppleSpell
    /// (сотни мс на main) — без прогрева этот фриз пришёлся бы на первый пробел
    /// пользователя после запуска. Вызывается отложенно из applicationDidFinishLaunching.
    @MainActor static func warmUp() {
        _ = languages()
        for lang in LayoutSwitcher.pairLanguages() {
            _ = FrequencyPacks.pack(for: lang)   // ~10 мс на пак
            _ = isBlind(lang)
        }
        _ = isValidWord("тест", lang: "ru")
        _ = isValidWord("test", lang: "en")
    }

    /// Годится ли слово как результат конверсии: системный словарь или скачанный частотный
    /// пак (сленг, имена, новые слова). Пак только для этой стороны: в субтитрах есть мусор
    /// («nen», «зна», «истори»), и для набранного слова и разбора хвоста он дал бы ложные
    /// «это слово» — там строгий isValidWord. Короче трёх букв в паке слов нет.
    @MainActor static func isValidTarget(_ word: String, lang: String) -> Bool {
        if word.count >= 4, BrandWords.all.contains(word.lowercased()) { return true }   // #34
        if word.count >= 3, let pack = FrequencyPacks.pack(for: lang), pack.contains(word.lowercased()) {
            return true
        }
        return isValidWordOrName(word, lang: lang)
    }

    /// 3.5.0b: слово словаря или имя собственное. Системный словарь знает «Яндекс», «Авито»,
    /// «Петербург» только с заглавной, а сюда слово приходит в нижнем регистре. Только для
    /// стороны цели (isValidTarget и разбор хвоста в plan): набранное проверяется строгим
    /// isValidWord, ветка иврита этот путь не зовёт. Только целиком буквенные: NSSpellChecker
    /// режет «Ub,,c» на «Ub» и «c», и с заглавной такие куски проходят как имена (стенд:
    /// «гиббс», «клэр» ложно уходили в латиницу). Порог в 4 буквы подтверждён стендом
    /// (docs/tools/autobench/run_head.sh).
    @MainActor static func isValidWordOrName(_ word: String, lang: String) -> Bool {
        if isValidWord(word, lang: lang) { return true }
        return word.count >= 4 && word.allSatisfy({ $0.isLetter })
            && isValidWord(capitalizedFirst(word), lang: lang)
    }

    static func capitalizedFirst(_ w: String) -> String { w.prefix(1).uppercased() + w.dropFirst() }

    /// true — слово есть в системном словаре языка (орфография корректна).
    @MainActor static func isValidWord(_ word: String, lang: String) -> Bool {
        let range = checker.checkSpelling(of: word, startingAt: 0, language: lang,
                                          wrap: false, inSpellDocumentWithTag: 0, wordCount: nil)
        return range.location == NSNotFound
    }
}

enum LayoutVerdict { case switchToConverted, keep, undecided }

/// Решает, набрано ли слово в неправильной раскладке. Точность важнее полноты:
/// при любой неуверенности → .undecided (ничего не делаем). Ручной триггер остаётся.
enum LayoutDetector {
    @MainActor
    static func decide(typed: String, converted: String, currentLang: String, otherLang: String, capsLock: Bool) -> LayoutVerdict {
        // always-convert — ЯВНЫЙ override: матчим по СКОНВЕРТИРОВАННОЙ (целевой) форме.
        // В список кладётся целевое слово (напр. «жоппа»); так правильно набранное слово
        // не даёт пинг-понг. Жёсткие гейты (secure/denied-app/never) проверены ДО decide.
        if AutoSwitchPolicy.isAlwaysConvert(converted) { return .switchToConverted }
        // Служба проверки орфографии не отвечает (#66: тайм-ауты при входе): любая проверка
        // даёт «слово», и решения были бы случайными. Ждём, ручной триггер работает.
        guard Dict.serviceReady else { return .undecided }

        // --- мягкие вето (дёшево, до словаря) ---
        // 1 буква — не трогаем никогда (неоднозначность запредельная). 2 буквы —
        // отдельная ветка ниже через частотный список (ShortWords), т.к. на такой длине
        // системный словарь ненадёжен; 3+ — обычный путь через NSSpellChecker.
        guard typed.count >= 2 else { return .undecided }
        // Обычный путь — набранное целиком буквенное. Плюс (issue #22, п.3) случай «буквы
        // на клавишах-пунктуации»: ё/х/ъ/ж/э/б/ю в ЙЦУКЕН живут на ` [ ] ; ' , . — тогда
        // typed содержит эти знаки, но КОНВЕРСИЯ целиком буквенная, и решает словарь ниже.
        // Хвостовые . , ; : уже отщеплены вызывающим (#15) + walk неоднозначности, поэтому
        // сюда доходит только начальная/срединная пунктуация («`krf»→ёлка, «rf;tncz»→
        // кажется) — там трактовки-как-знак-препинания нет, а «дел.»/«думаю» отсеяны выше.
        // #64: слова через дефис («xnj-nj» → «что-то», «gj-heccrb» → «по-русски»). Дефис на одной
        // клавише в обеих раскладках, поэтому он есть и в набранном, и в образе, и проверка
        // «целиком буквы» отсекала их всегда. Пропускаем только буквы через одиночные дефисы
        // внутри, на тех же местах; «-v», «--help», «a--b» по-прежнему не слова. Словарь ниже
        // режет по дефису и принимает образ, только если словарны все части.
        let hyphenated = isHyphenWord(typed) && isHyphenWord(converted)
            && hyphenOffsets(typed) == hyphenOffsets(converted)
        guard typed.allSatisfy({ $0.isLetter }) || converted.allSatisfy({ $0.isLetter }) || hyphenated else {
            return .undecided // цифры/URL/код/почта/эмодзи
        }
        // Через дефис бывают и междометия, и слова по буквам («hey-ey», «шу-шу-шу», «д-е-н-ь-г-и»):
        // словарь прощает куски в 1-2 буквы, и без этих правил они уходили в другую раскладку.
        // Части от двух букв; двухбуквенная часть образа засчитывается, только если это частое
        // короткое слово («из», «за», «то», «по»). Нет списка коротких слов — только части от трёх.
        if hyphenated {
            let convParts = converted.split(separator: "-").map { $0.lowercased() }
            guard convParts.allSatisfy({ $0.count >= 2 }) else { return .undecided }
            let othShort = ShortWords.common(String(otherLang.prefix(2)))
            guard convParts.allSatisfy({ $0.count >= 3 || othShort?.contains($0) == true }) else {
                return .undecided
            }
        }
        // Под Caps Lock весь текст в ВЕРХНЕМ регистре — это НЕ акроним и НЕ camelCase,
        // поэтому эти два вето применяем только когда Caps Lock выключен.
        if !capsLock {
            if isAllCaps(typed) { return .undecided }                      // акронимы
            if looksLikeCodeIdentifier(typed), !isTwoCapsTypo(typed, converted) {
                return .undecided                                           // camelCase / смешанные алфавиты
            }
        }

        let cur = String(currentLang.prefix(2))
        let oth = String(otherLang.prefix(2))

        // --- Пары со слепым словарём: иврит (с 3.0) и любой язык, где проба словаря слепа ---
        // Системный словарь иврита, греческого, польского и ещё десятка языков принимает
        // любой набор букв как «валидное слово» (Dict.isBlind), двусторонняя проверка на этой
        // стороне невозможна. Без этой ветки пара en↔el переводила любую английскую опечатку
        // в греческий. Поэтому конвертим ТОЛЬКО при положительном сигнале второй стороны её
        // собственным словарём:
        //   • набрано в слепой раскладке, а конверсия — валидное слово второй раскладки
        //     → задумана она, конвертим. Только для иврита, у которого есть список частых
        //     слов: без него правильно набранное частое слово уходило бы в свой образ
        //     («δεν» → «den», «σας» → «saw»), а проверить набранное нечем;
        //   • набрано во второй раскладке и это её валидное слово → keep (не трогаем);
        //   • всё остальное (имена, бренды, опечатки, «задуман слепой язык») → .undecided:
        //     направление «в слепой язык» без словаря честно не решаемо — точность важнее
        //     полноты. Ручной триггер конвертирует любые пары всегда.
        // Второй словарь берём по ЯЗЫКУ ПАРЫ (ru/de/fr/…), не хардкодим en — иначе
        // пара русский+иврит конвертила бы каждое валидное русское слово в иврит
        // (ревью-находка июльского аудита).
        // Две буквы при частотных списках у ОБОИХ языков уходят в общую ветку ShortWords ниже:
        // она словарём не пользуется. Сейчас списки есть только у ru и en (оба не слепые), так
        // что это задел на список для слепого языка (греческий из PR #60). Нет списка — короткие
        // не трогаем.
        let curBlind = isDictionaryBlind(cur), othBlind = isDictionaryBlind(oth)
        let shortListsBoth = ShortWords.common(cur) != nil && ShortWords.common(oth) != nil
        if (curBlind || othBlind) && !(typed.count == 2 && shortListsBoth) {
            guard typed.count >= 3 else { return .undecided }
            let sideLang = curBlind ? oth : cur
            guard !isDictionaryBlind(sideLang), Dict.isAvailable(sideLang) else { return .undecided }
            if curBlind {
                guard isHebrew(cur) else { return .undecided }
                // Набрано частое ивритское слово: его образ в другой раскладке бывает настоящим
                // словом («בוא» → «cut», «מקבל» → «neck»), а проверить набранное системным
                // словарём нельзя (он принимает любые буквы). Такое слово не трогаем.
                if HebrewCommonWords.contains(typed) { return .keep }
                // NSSpellChecker токенизирует («привет!» для него валиден), а часть ивритских
                // букв живёт на пунктуационных клавишах — EN-образ КОРРЕКТНОГО иврита может
                // получиться «слово + пунктуация» и ложно пройти словарь (ревью-находка,
                // тот же класс, что «думаю vs дума.» в 2.7.0). Словарю отдаём только
                // целиком буквенный образ; иначе .undecided — ручной триггер работает.
                guard converted.allSatisfy({ $0.isLetter }) else { return .undecided }
                // Строгий системный словарь, не пак: второй проверки (набранного иврита) тут нет,
                // и мусор субтитров («thi», «gus») портил бы правильно набранный иврит.
                return Dict.isValidWord(converted.lowercased(), lang: sideLang)
                    ? .switchToConverted : .undecided
            }
            return Dict.isValidWord(typed.lowercased(), lang: sideLang) ? .keep : .undecided
        }

        // --- Короткие (2-буквенные) слова: позитивный частотный сигнал (3.1, issue #22) ---
        // NSSpellChecker на длине 2 принимает почти любой набор букв за «слово», поэтому
        // обычная двусторонняя проверка тут ненадёжна (ради этого и стоял гейт count>=3).
        // Вместо словаря — компактный список ЧАСТЫХ коротких слов (ShortWords), строго как
        // позитивный сигнал: конвертим 2 буквы ТОЛЬКО если конверсия — частое слово целевого
        // языка, а набранное — не частое слово текущего (симметрия как у иврит-ветки).
        // Коллизий «частое↔частое» нет (аудит образов раскладки). Пары с языком без списка
        // сюда не попадают → 2-буквенные, как и раньше, не трогаются.
        if typed.count == 2 {
            guard let othShort = ShortWords.common(oth) else { return .undecided }
            if let curShort = ShortWords.common(cur), curShort.contains(typed.lowercased()) {
                return .keep   // уже частое слово в текущей раскладке — не трогаем
            }
            return othShort.contains(converted.lowercased()) ? .switchToConverted : .undecided
        }

        // Словарь — без учёта регистра (Caps Lock не должен мешать определению слова).
        guard Dict.isAvailable(oth) else { return .undecided }
        // #54: NSSpellChecker режет по не-буквам, и «f[[f[f» (смех «аххаха» в латинице) для него —
        // одиночные «f», то есть слово. Буквы на клавишах-знаках (х ъ ё ж б ю) дают в образе
        // ` [ ] ; , . — внутри английского слова их не бывает. Образ должен быть словом:
        // буквы и одиночный апостроф или дефис внутри (don't).
        guard isWordShape(converted) else { return .keep }
        guard Dict.isValidTarget(converted.lowercased(), lang: oth) else { return .keep }
        // NSSpellChecker токенизирует по любому не-букве: «k.lb» для него «k» + «lb», «dc§» —
        // «dc», и оба «валидны», поэтому «люди» и «всё» оставались набранными. Словом текущего
        // языка набранное считаем, только если это буквы (апостроф внутри допустим) с
        // возможной пунктуацией на конце: «he,» — англ. «he» с запятой, тут токенизация как
        // раз защищает от «руб».
        // Двухбуквенное тело с знаком («im.» → «шью» после разбора хвоста) словарь не
        // различает, поэтому ещё и частотный список коротких слов текущего языка.
        if Dict.isAvailable(cur), let body = wordBody(typed) {
            if Dict.isValidWord(typed.lowercased(), lang: cur) { return .keep }
            if body.count == 2, ShortWords.common(cur)?.contains(body.lowercased()) == true { return .keep }
        }
        // Правильно набранное слово через дефис («well-known», «что-то») не трогаем, и если хоть
        // одна его часть — слово своего языка («hey-ey», «bu-but»): так пишут междометия и заикание.
        if hyphenated, Dict.isAvailable(cur) {
            if Dict.isValidWord(typed.lowercased(), lang: cur) { return .keep }
            let curShort = ShortWords.common(cur)
            for part in typed.split(separator: "-").map({ $0.lowercased() }) {
                if part.count >= 3, Dict.isValidWord(part, lang: cur) { return .keep }
                if part.count == 2, curShort?.contains(part) == true { return .keep }
            }
        }
        return .switchToConverted
    }

    /// Буквы через одиночные дефисы внутри, хотя бы один дефис: «что-то», «по-настоящему».
    static func isHyphenWord(_ s: String) -> Bool {
        guard let first = s.first, let last = s.last, first.isLetter, last.isLetter,
              s.contains("-"), !s.contains("--") else { return false }
        return s.allSatisfy { $0.isLetter || $0 == "-" }
    }

    static func hyphenOffsets(_ s: String) -> [Int] {
        s.enumerated().compactMap { $0.element == "-" ? $0.offset : nil }
    }

    /// Тело слова без пунктуации на конце, если набранное похоже на слово (буквы, апостроф
    /// внутри допустим); иначе nil.
    static func wordBody(_ s: String) -> Substring? {
        let trailing: Set<Character> = [",", ".", "!", "?", ";", ":", ")"]
        var body = s[...]
        while let last = body.last, trailing.contains(last) { body = body.dropLast() }
        guard !body.isEmpty, body.allSatisfy({ $0.isLetter || $0 == "'" || $0 == "’" }) else { return nil }
        return body
    }

    /// Буквы, между которыми допустим одиночный апостроф или дефис: «don't», «что-то», «it's».
    /// Знак только внутри и не два подряд: NSSpellChecker режет «Ub,,c» на куски и принимает их,
    /// поэтому всё остальное не слово (#51, #54).
    static func isWordShape(_ s: String) -> Bool {
        guard let first = s.first, let last = s.last, first.isLetter, last.isLetter else { return false }
        var prevJoiner = false
        for ch in s {
            if ch.isLetter { prevJoiner = false; continue }
            guard "'’-".contains(ch), !prevJoiner else { return false }
            prevJoiner = true
        }
        return true
    }

    /// Знаки, которые не бывают ни частью слова, ни концом фразы сразу после слова.
    /// В ЙЦУКЕН на этих клавишах ё, х, ъ (issue #35).
    static let neverInWord: Set<Character> = ["`", "[", "]"]

    enum TrailingResolution: Equatable {
        case ambiguous
        /// Сколько символов хвоста на самом деле буквы слова (0 = хвост целиком пунктуация).
        case extend(Int)
    }

    /// Хвост слова: где кончается слово, а где начинается пунктуация (issue #15 → #35).
    /// Клавиши . , ; ` [ ] в EN — это буквы ю б ж ё х ъ в ЙЦУКЕН, поэтому «levf.» — это
    /// «дума.» или «думаю». Перебираем разрезы: слово = ядро + k букв хвоста, остаток
    /// хвоста — литерал. Разрез правдоподобен, если слово за ним словарное (длиннее одной
    /// буквы: однобуквенные «и», «в», «о» словарь принимает всегда) и следующий набранный
    /// знак может закончить слово — ` [ ] не может. Один правдоподобный разрез → он и есть;
    /// два и больше («дума.» / «думаю») → неоднозначность, точность важнее полноты;
    /// ни одного → как раньше, ядро без хвоста (решает decide).
    static func resolveTrailing(typed: [Character], converted: [Character], coreLength: Int,
                                isValid: (String) -> Bool) -> TrailingResolution {
        var letters = 0
        while coreLength + letters < converted.count, converted[coreLength + letters].isLetter { letters += 1 }
        guard letters > 0 else { return .extend(0) }
        var plausible: [Int] = []
        for k in 0...letters {
            let end = coreLength + k
            if k < letters, neverInWord.contains(typed[end]) { continue }
            guard end >= 2, isValid(String(converted[..<end]).lowercased()) else { continue }
            plausible.append(k)
            if plausible.count > 1 { return .ambiguous }
        }
        return .extend(plausible.first ?? 0)
    }

    enum AutoPlan: Equatable {
        case convert(coreLength: Int)
        case skip(LayoutVerdict)
        case ambiguous
    }

    /// Решение автоконверсии по слову целиком: отщепить хвост (#15), разобрать его (#35),
    /// спросить decide. typed/converted — полное слово; canSplit — инвариант «1 клавиша =
    /// 1 символ» (при слиянии графем хвост не трогаем). coreLength в .convert — сколько
    /// символов конвертировать; остальное возвращается в поле литералом.
    /// suffixConvertible — хвост будет переведён сквозь пару (не так для текста, проброшенного
    /// удалёнкой: там он остаётся литералом), см. trailingCoreLength.
    @MainActor
    static func plan(typed: String, converted: String, canSplit: Bool,
                     currentLang: String, otherLang: String, capsLock: Bool,
                     suffixConvertible: Bool = true) -> AutoPlan {
        let t = Array(typed), c = Array(converted)
        var coreLength = t.count
        let core = trailingCoreLength(typed: typed, converted: converted, suffixConvertible: suffixConvertible)
        if canSplit, core < t.count, core > 0, c.count == t.count {
            coreLength = core
            // Для слепого словаря (иврит и др.) разбор не нужен: направление в такой язык
            // авто-путём не конвертится by design, а словарь принимает любые буквы.
            if !isDictionaryBlind(otherLang), Dict.isAvailable(otherLang) {
                let oth = String(otherLang.prefix(2))
                switch resolveTrailing(typed: t, converted: c, coreLength: coreLength,
                                       isValid: { Dict.isValidWord($0, lang: oth) }) {
                case .ambiguous: return .ambiguous
                case .extend(let k):
                    // 3.5.0b: ядро не слово, разреза строгий словарь не нашёл, а буквы целиком — имя
                    // («lilhl;» → «Джордж», «dbrnjhb.» → «Викторию»): конвертируем слово
                    // целиком. Иначе ушло бы одно ядро («джорд;»). В сам разбор имена не
                    // берём: «Котору», «Каку» с заглавной проходят, и «которую» стало бы
                    // неоднозначным (стенд).
                    var end = coreLength
                    while end < c.count, c[end].isLetter { end += 1 }
                    if k == 0, end > coreLength,
                       !Dict.isValidWord(String(c[..<coreLength]).lowercased(), lang: oth),
                       Dict.isValidWordOrName(String(c[..<end]).lowercased(), lang: oth) {
                        coreLength = end
                    } else {
                        coreLength += k
                    }
                }
            }
        }
        let verdict = decide(typed: String(t[..<coreLength]), converted: String(c[..<coreLength]),
                             currentLang: currentLang, otherLang: otherLang, capsLock: capsLock)
        return verdict == .switchToConverted ? .convert(coreLength: coreLength) : .skip(verdict)
    }

    /// issue #15: отщепляет прилипшую к концу слова пунктуацию ("ghbdtn," → ядро 6 + ",").
    /// Ядро детектится и конвертится как обычно, хвост возвращается в поле ЛИТЕРАЛОМ —
    /// конвертировать его по кейкодам нельзя: клавиша ',' в EN — это 'б' в RU, а
    /// запятая RU (Shift+6) в EN — '^'. Набор консервативный: цифры, дефис, @/#
    /// НЕ отщепляем — для URL/кода/почты вето детектора отрабатывает по делу.
    /// Кавычки ' и " исключены сознательно: смарт-пунктуация приложений подменяет их
    /// типографскими, а на dead-key раскладках (U.S. International) апостроф — dead key;
    /// оба случая ломают счёт/литеральность. «…»/«»/– недостижимы из буфера (Option-слой).
    /// ВАЖНО: '.', ',', ';', ':' в EN — клавиши букв ю/б/ж/Ж в ЙЦУКЕН, поэтому вызывающий
    /// ОБЯЗАН проверить полную конверсию по словарю (неоднозначность «думаю» vs «дума.»).
    /// Также ` [ ] — клавиши ё/х/ъ: отщепляем их с хвоста, чтобы тот же walk неоднозначности
    /// сработал симметрично (issue #22-скептик: иначе «ружьё»/«цех» шли бы мимо проверки).
    static func splitTrailingPunctuation(_ s: String) -> (coreLength: Int, suffix: String) {
        var core = s[...]
        while let last = core.last, trailingPunct.contains(last) { core = core.dropLast() }
        return (core.count, String(s.dropFirst(core.count)))
    }

    static let trailingPunct: Set<Character> = [",", ".", "!", "?", ";", ":", ")", "`", "[", "]"]

    /// Знаки конца фразы, которые переводим сквозь пару раскладок (#33, #41); тот же список
    /// ограничивает DynamicKeyMapping.punctApply.
    static let sentencePunctuation: Set<Character> = Set("?,.!;:…")

    /// Где кончается слово (#15, #41). С конца отщепляем знаки из trailingPunct и ещё символы,
    /// на месте которых в целевой раскладке стоит знак конца фразы. На «Русской — ПК» Shift+6
    /// («^» в английской) — двоеточие, на маковской «Русской» Shift+6 и Shift+7 («^», «&») —
    /// запятая и точка: без этого «ntcn^» целиком шло в детектор как слово со странным
    /// символом, и любое слово перед запятой или в конце фразы оставалось как есть. Второе
    /// правило — только когда хвост будет переведён (suffixConvertible), иначе вышло бы «тест^».
    /// Ту же длину ядра берёт проверка «Никогда не конвертировать».
    static func trailingCoreLength(typed: String, converted: String, suffixConvertible: Bool) -> Int {
        let t = Array(typed), c = Array(converted)
        guard suffixConvertible, c.count == t.count else { return splitTrailingPunctuation(typed).coreLength }
        var core = t.count
        while core > 0 {
            let ch = t[core - 1]
            // @ и # не трогаем, как и в trailingPunct: почта, теги (на испанской и болгарской
            // парах на их клавишах стоят «!» и «?»).
            let symbol = !ch.isLetter && !ch.isNumber && (ch.isPunctuation || ch.isSymbol) && ch != "@" && ch != "#"
            guard trailingPunct.contains(ch) || (symbol && sentencePunctuation.contains(c[core - 1])) else { break }
            core -= 1
        }
        return core
    }

    /// Язык — иврит (BCP-47 `he` или устаревший `iw`). 3.0: гейт кросс-скрипт-детекта.
    static func isHebrew(_ lang: String) -> Bool {
        let two = lang.lowercased().prefix(2)
        return two == "he" || two == "iw"
    }

    /// Словарь языка не годится для проверки: иврит всегда (3.0), остальные по пробе Dict.isBlind.
    @MainActor static func isDictionaryBlind(_ lang: String) -> Bool {
        isHebrew(lang) || Dict.isBlind(lang)
    }

    static func isAllCaps(_ s: String) -> Bool {
        s == s.uppercased() && s != s.lowercased()
    }

    /// «RJulf» → «КОгда», «NT,z» → «ТЕбя» (#49): две заглавные в начале — опечатка, а не код,
    /// её решает словарь. Форму «две заглавные, дальше строчные» требуем от образа: в набранном
    /// на месте б, ж, ю стоят знаки. От четырёх букв (на трёх образ единиц бывает словом:
    /// «GHz» → «ПРя»). Образ не по форме («ДЖош» → «L:ji») словарь режет на куски и принимает —
    /// такие не берём. Смесь латиницы и кириллицы («ЗДecь» из субтитров) остаётся кодом.
    static func isTwoCapsTypo(_ typed: String, _ converted: String) -> Bool {
        let t = Array(typed)
        return converted.count >= 4 && TextFixes.isTwoCaps(converted) && t.count == converted.count
            && t[0].isUppercase && t[1].isUppercase && !t.dropFirst(2).contains(where: { $0.isUppercase })
            && !mixesLatinAndCyrillic(typed)
    }

    /// Похоже на программный идентификатор: внутренняя заглавная (camelCase/PascalCase)
    /// или смешение латиницы и кириллицы в одном токене → почти всегда код, не слово.
    static func looksLikeCodeIdentifier(_ s: String) -> Bool {
        for (i, c) in s.enumerated() where i > 0 && c.isUppercase { return true }
        return mixesLatinAndCyrillic(s)
    }

    static func mixesLatinAndCyrillic(_ s: String) -> Bool {
        var hasLatin = false, hasCyrillic = false
        for u in s.unicodeScalars {
            switch u.value {
            case 0x41...0x5A, 0x61...0x7A: hasLatin = true
            case 0x0400...0x04FF: hasCyrillic = true
            default: break
            }
        }
        return hasLatin && hasCyrillic
    }
}

/// Политика безопасности авто-конвертации.
enum AutoSwitchPolicy {
    /// Активен ли защищённый ввод (поле пароля, Secure Keyboard Entry в терминале) —
    /// тогда авто-конвертацию НЕ делаем (приватность; пароль не трогаем).
    static var secureInputActive: Bool { IsSecureEventInputEnabled() }

    /// Имя приложения, удерживающего защищённый ввод (Word, Terminal, менеджер
    /// паролей, loginwindow при системном запросе пароля и т.п.), или nil если
    /// определить не удалось. Читаем PID из IORegistry (то же, что `ioreg`:
    /// IOConsoleUsers → kCGSSessionSecureInputPID) и резолвим в человекочитаемое имя.
    static func secureInputHolderName() -> String? {
        let entry = IORegistryEntryFromPath(kIOMainPortDefault, "IOService:/IOResources")
        guard entry != 0 else { return nil }
        defer { IOObjectRelease(entry) }
        guard let sessions = IORegistryEntryCreateCFProperty(
            entry, "IOConsoleUsers" as CFString, kCFAllocatorDefault, 0
        )?.takeRetainedValue() as? [[String: Any]] else { return nil }
        for s in sessions {
            guard let raw = s["kCGSSessionSecureInputPID"] as? Int, raw != 0 else { continue }
            let pid = pid_t(raw)
            if let app = NSRunningApplication(processIdentifier: pid)?.localizedName, !app.isEmpty {
                return app
            }
            var buf = [CChar](repeating: 0, count: 4096)      // системные процессы (loginwindow) — не GUI-приложения
            let len = proc_pidpath(pid, &buf, 4096)
            if len > 0 {
                let bytes = buf.prefix(Int(len)).map { UInt8(bitPattern: $0) }
                let name = (String(decoding: bytes, as: UTF8.self) as NSString).lastPathComponent
                if !name.isEmpty { return name }
            }
            return nil
        }
        return nil
    }

    /// Дефолтный список приложений, где авто выключено: терминалы, IDE, менеджеры
    /// паролей. Возвращается, пока пользователь не отредактировал список
    /// (см. SettingsManager.deniedApps). Запись с суффиксом "*" — префикс (весь вендор).
    static let defaultDeniedApps: [String] = [
        "com.apple.Terminal", "com.googlecode.iterm2", "net.kovidgoyal.kitty",
        "io.alacritty", "com.github.wez.wezterm", "dev.warp.Warp-Stable", "co.zeit.hyper",
        "com.apple.dt.Xcode", "com.microsoft.VSCode", "com.microsoft.VSCodeInsiders",
        "com.sublimetext.4", "com.todesktop.230313mzl4w4u92", "com.google.android.studio",
        "com.jetbrains.*",
        "com.1password.1password", "com.agilebits.onepassword7",
        "com.bitwarden.desktop", "org.keepassxc.keepassxc",
    ]

    /// Менеджеры паролей — несъёмные из списка в UI (безопасность).
    static let protectedApps: Set<String> = [
        "com.1password.1password", "com.agilebits.onepassword7",
        "com.bitwarden.desktop", "org.keepassxc.keepassxc",
    ]

    /// Терминалы: в них нет OS-выделения текста, поэтому «конвертация строки» (#24) через
    /// Shift+Cmd+← не выделяет строку, а в Terminal.app клавиши протекают мусором. Для них
    /// режим «вся строка» деградирует на буферный путь (последнее слово — он в терминалах
    /// работает, backspace+перепечатка). Список — терминалы из defaultDeniedApps.
    static let terminalApps: Set<String> = [
        "com.apple.Terminal", "com.googlecode.iterm2", "net.kovidgoyal.kitty",
        "io.alacritty", "com.github.wez.wezterm", "dev.warp.Warp-Stable", "co.zeit.hyper",
    ]
    static func isTerminalApp(_ bundleID: String?) -> Bool {
        guard let id = bundleID else { return false }
        return terminalApps.contains(id)
    }

    static let browsers: Set<String> = [
        "com.google.Chrome", "com.google.Chrome.beta", "com.google.Chrome.dev", "com.google.Chrome.canary",
        "org.chromium.Chromium", "com.apple.Safari", "com.apple.SafariTechnologyPreview",
        "org.mozilla.firefox", "org.mozilla.firefoxdeveloperedition", "org.mozilla.nightly",
        "ru.yandex.desktop.yandex-browser", "com.microsoft.edgemac", "com.brave.Browser",
        "com.operasoftware.Opera", "com.vivaldi.Vivaldi", "company.thebrowser.Browser",
        "company.thebrowser.dia", "app.zen-browser.zen", "at.studio.AsideBrowser",   // #61
    ]
    static func isBrowser(_ bundleID: String?) -> Bool {
        guard let id = bundleID else { return false }
        return browsers.contains(id)
    }

    static func isDeniedApp(_ bundleID: String?) -> Bool {
        guard let id = bundleID else { return false }
        // Менеджеры паролей — жёсткий, не зависящий от пользовательского списка гейт:
        // их нельзя разблокировать ни через UI, ни через рассинхрон дефолтов.
        if protectedApps.contains(id) { return true }
        for entry in SettingsManager.shared.deniedApps {
            if entry.hasSuffix("*") {
                if id.hasPrefix(String(entry.dropLast())) { return true }
            } else if entry == id {
                return true
            }
        }
        return false
    }

    /// Слово в списке never-convert (обе стороны пары, без регистра).
    static func isDeniedWord(_ typed: String, _ converted: String) -> Bool {
        let set = SettingsManager.shared.deniedWordsSet
        guard !set.isEmpty else { return false }
        return set.contains(typed.lowercased()) || set.contains(converted.lowercased())
    }

    /// Слово в списке always-convert — матчим по СКОНВЕРТИРОВАННОЙ (целевой) форме.
    /// В список кладётся «целевое» слово (что должно получиться), а не мусор раскладки —
    /// иначе правильно набранное слово конвертилось бы обратно (пинг-понг).
    static func isAlwaysConvert(_ converted: String) -> Bool {
        let set = SettingsManager.shared.alwaysConvertWordsSet
        guard !set.isEmpty else { return false }
        return set.contains(converted.lowercased())
    }

    /// Клиенты удалённого рабочего стола: когда такое окно в фокусе, текст живёт
    /// на ДРУГОЙ машине — наш инстанс должен молчать и уступить удалённому RuSwitcher.
    static let remoteClients: Set<String> = [
        "com.apple.ScreenSharing",   // Apple «Общий экран» / Screen Sharing.app
        "com.apple.RemoteDesktop",   // Apple Remote Desktop
    ]

    static func isRemoteDesktopClient(_ bundleID: String?) -> Bool {
        guard let id = bundleID else { return false }
        return remoteClients.contains(id)
    }

    /// Правило «уступи удалёнке»: режим удалённого стола включён И в фокусе клиент
    /// удалёнки → этот инстанс ничего не делает (ни триггер, ни авто), чтобы не
    /// дублировать работу инстанса на контролируемой машине.
    static var shouldDeferToRemoteClient: Bool {
        guard SettingsManager.shared.remoteDesktopMode else { return false }
        return isRemoteDesktopClient(NSWorkspace.shared.frontmostApplication?.bundleIdentifier)
    }
}
