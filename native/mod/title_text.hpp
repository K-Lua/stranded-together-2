// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// The mod's own lines in the title menu, in every language the game's texts come in. {} is a player's name, a number or a reason. In languages
// that bend names a sentence is built so that the name stands as it is.
#include <iterator>
#include <string>

namespace st2::title {

enum class Said : unsigned char {
    failed, steam, code, mod, game, full, removed, gone, waiting, silent, no_line, again, getting, percent, loading, choosing, host_loading, scene, new_game, useless,
    invitation, session, host, host_first, count
};
struct Words { int language; const char* line[static_cast<int>(Said::count)]; };   // language: the game's own number for it (ELanguage)
inline constexpr Words kWords[] = {
    {1, {"Cannot join: {}", "Waiting for Steam", "Wrong join code", "The host has another version of the mod", "The host has another version of the game", "The session is full",
         "{} has removed you", "{} has left the session", "Waiting for the host", "The host does not answer", "No connection to {}", "Join {} again", "Getting the world",
         "Getting the world {}%", "Loading", "Waiting for {} to choose a save", "Waiting for {}: loading", "Waiting for {}: a scene is playing", "{} is starting a new game",
         "The host's world could not be used", "Quit the game to accept the invitation", "Continue the session", "the host", "The host"}},
    {2, {"Impossible de rejoindre : {}", "En attente de Steam", "Code d'invitation incorrect", "L'hôte a une autre version du mod", "L'hôte a une autre version du jeu",
         "La session est complète", "{} vous a retiré de la session", "{} a quitté la session", "En attente de l'hôte", "L'hôte ne répond pas", "Aucune connexion : {}",
         "Rejoindre à nouveau : {}", "Réception du monde", "Réception du monde : {} %", "Chargement", "En attente : {} choisit une sauvegarde", "En attente : {} charge une partie",
         "En attente : {} regarde une scène", "{} commence une nouvelle partie", "Le monde de l'hôte n'a pas pu être utilisé", "Quittez le jeu pour accepter l'invitation",
         "Reprendre la session", "l'hôte", "L'hôte"}},
    {3, {"No se puede entrar: {}", "Esperando a Steam", "Código de acceso incorrecto", "El anfitrión tiene otra versión del mod", "El anfitrión tiene otra versión del juego",
         "La sesión está llena", "{} te ha expulsado", "{} ha salido de la sesión", "Esperando al anfitrión", "El anfitrión no responde", "Sin conexión: {}", "Volver a entrar: {}",
         "Recibiendo el mundo", "Recibiendo el mundo: {} %", "Cargando", "Esperando: {} está eligiendo una partida", "Esperando: {} está cargando", "Esperando: {} está viendo una escena",
         "{} está empezando una partida nueva", "No se ha podido usar el mundo del anfitrión", "Sal del juego para aceptar la invitación", "Continuar la sesión", "el anfitrión", "El anfitrión"}},
    {4, {"Beitritt nicht möglich: {}", "Warten auf Steam", "Falscher Beitrittscode", "Der Host hat eine andere Version der Mod", "Der Host hat eine andere Version des Spiels",
         "Die Sitzung ist voll", "{} hat dich entfernt", "{} hat die Sitzung verlassen", "Warten auf den Host", "Der Host antwortet nicht", "Keine Verbindung: {}", "Wieder beitreten: {}",
         "Die Welt wird übertragen", "Die Welt wird übertragen: {} %", "Laden", "Warten: {} wählt einen Spielstand", "Warten: {} lädt", "Warten: {} sieht eine Szene",
         "{} beginnt ein neues Spiel", "Die Welt des Hosts konnte nicht verwendet werden", "Beende das Spiel, um die Einladung anzunehmen", "Sitzung fortsetzen", "der Host", "Der Host"}},
    {5, {"Impossibile unirsi: {}", "In attesa di Steam", "Codice di accesso errato", "L'host ha un'altra versione della mod", "L'host ha un'altra versione del gioco",
         "La sessione è al completo", "{} ti ha rimosso", "{} ha lasciato la sessione", "In attesa dell'host", "L'host non risponde", "Nessuna connessione: {}", "Unisciti di nuovo: {}",
         "Ricezione del mondo", "Ricezione del mondo: {}%", "Caricamento", "In attesa: {} sta scegliendo un salvataggio", "In attesa: {} sta caricando", "In attesa: {} sta guardando una scena",
         "{} sta iniziando una nuova partita", "Impossibile usare il mondo dell'host", "Esci dal gioco per accettare l'invito", "Continua la sessione", "l'host", "L'host"}},
    {6, {"Deelnemen lukt niet: {}", "Wachten op Steam", "Verkeerde deelnamecode", "De host heeft een andere versie van de mod", "De host heeft een andere versie van het spel",
         "De sessie is vol", "{} heeft je verwijderd", "{} heeft de sessie verlaten", "Wachten op de host", "De host antwoordt niet", "Geen verbinding met {}", "Opnieuw meedoen met {}",
         "De wereld wordt opgehaald", "De wereld wordt opgehaald: {}%", "Laden", "Wachten: {} kiest een opgeslagen spel", "Wachten: {} is aan het laden", "Wachten: {} bekijkt een scène",
         "{} begint een nieuw spel", "De wereld van de host kon niet worden gebruikt", "Sluit het spel af om de uitnodiging te accepteren", "Sessie voortzetten", "de host", "De host"}},
    {7, {"Não é possível entrar: {}", "À espera do Steam", "Código de acesso errado", "O anfitrião tem outra versão do mod", "O anfitrião tem outra versão do jogo",
         "A sessão está cheia", "{} removeu-te da sessão", "{} saiu da sessão", "À espera do anfitrião", "O anfitrião não responde", "Sem ligação: {}", "Voltar a entrar: {}",
         "A receber o mundo", "A receber o mundo: {}%", "A carregar", "À espera: {} está a escolher um jogo gravado", "À espera: {} está a carregar", "À espera: {} está a ver uma cena",
         "{} está a começar um novo jogo", "Não foi possível usar o mundo do anfitrião", "Sai do jogo para aceitar o convite", "Continuar a sessão", "o anfitrião", "O anfitrião"}},
    {8, {"無法加入：{}", "正在等待 Steam", "加入代碼錯誤", "房主的模組版本不同", "房主的遊戲版本不同", "房間已滿", "{} 已將你移出房間", "{} 已離開房間", "正在等待房主", "房主沒有回應", "與 {} 沒有連線",
         "重新加入 {} 的房間", "正在接收世界", "正在接收世界 {}%", "載入中", "正在等待 {} 選擇存檔", "正在等待 {}：載入中", "正在等待 {}：劇情播放中", "{} 正在開始新遊戲", "無法使用房主的世界",
         "請先退出遊戲再接受邀請", "繼續連線遊戲", "房主", "房主"}},
    {9, {"참가할 수 없음: {}", "Steam을 기다리는 중", "참가 코드가 잘못되었습니다", "호스트의 모드 버전이 다릅니다", "호스트의 게임 버전이 다릅니다", "세션이 가득 찼습니다", "세션에서 제외되었습니다",
         "{} 님이 세션을 떠났습니다", "호스트를 기다리는 중", "호스트가 응답하지 않습니다", "{} 님과 연결되어 있지 않음", "{} 님의 세션에 다시 참가", "월드를 받는 중", "월드를 받는 중 {}%", "로딩 중",
         "{} 님이 저장 데이터를 고르는 중", "{} 님이 로딩 중", "{} 님이 장면을 보는 중", "{} 님이 새 게임을 시작하는 중", "호스트의 월드를 사용할 수 없습니다", "초대를 수락하려면 게임을 종료하십시오",
         "세션 계속하기", "호스트", "호스트"}},
    {10, {"Не удаётся войти: {}", "Ожидание Steam", "Неверный код", "У хоста другая версия мода", "У хоста другая версия игры", "В сессии нет мест", "Вас исключили из сессии",
          "{} больше не в сессии", "Ожидание хоста", "Хост не отвечает", "Нет связи: {}", "Вернуться в сессию: {}", "Получение мира", "Получение мира: {} %", "Загрузка",
          "Ожидание: {} выбирает сохранение", "Ожидание: {} загружает игру", "Ожидание: {} смотрит сцену", "{} начинает новую игру", "Мир хоста не удалось использовать",
          "Выйдите из игры, чтобы принять приглашение", "Продолжить сессию", "хост", "Хост"}},
    {11, {"Nie można dołączyć: {}", "Oczekiwanie na Steam", "Błędny kod dołączenia", "Host ma inną wersję moda", "Host ma inną wersję gry", "Sesja jest pełna", "Usunięto cię z sesji",
          "{} nie jest już w sesji", "Oczekiwanie na hosta", "Host nie odpowiada", "Brak połączenia: {}", "Dołącz ponownie: {}", "Pobieranie świata", "Pobieranie świata: {}%", "Wczytywanie",
          "Oczekiwanie: {} wybiera zapis gry", "Oczekiwanie: {} wczytuje grę", "Oczekiwanie: {} ogląda scenę", "{} zaczyna nową grę", "Nie udało się użyć świata hosta",
          "Zamknij grę, aby przyjąć zaproszenie", "Kontynuuj sesję", "host", "Host"}},
    {16, {"参加できません: {}", "Steamを待っています", "参加コードが違います", "ホストのMODのバージョンが異なります", "ホストのゲームのバージョンが異なります", "セッションは満員です", "{}があなたを退出させました",
          "{}がセッションを退出しました", "ホストを待っています", "ホストが応答しません", "{}と接続していません", "{}のセッションに再参加", "ワールドを受信中", "ワールドを受信中 {}%", "ロード中",
          "{}がセーブデータを選択中", "{}がロード中", "{}がシーンを視聴中", "{}がニューゲームを開始中", "ホストのワールドを使用できませんでした", "招待を受けるにはゲームを終了してください", "セッションを続ける", "ホスト", "ホスト"}},
    {17, {"No se puede entrar: {}", "Esperando a Steam", "Código de acceso incorrecto", "El anfitrión tiene otra versión del mod", "El anfitrión tiene otra versión del juego",
          "La sesión está llena", "{} te sacó de la sesión", "{} salió de la sesión", "Esperando al anfitrión", "El anfitrión no responde", "Sin conexión: {}", "Volver a entrar: {}",
          "Recibiendo el mundo", "Recibiendo el mundo: {}%", "Cargando", "Esperando: {} está eligiendo una partida", "Esperando: {} está cargando", "Esperando: {} está viendo una escena",
          "{} está empezando una partida nueva", "No se pudo usar el mundo del anfitrión", "Sal del juego para aceptar la invitación", "Continuar la sesión", "el anfitrión", "El anfitrión"}},
    {18, {"Não foi possível entrar: {}", "Aguardando o Steam", "Código de acesso incorreto", "O anfitrião tem outra versão do mod", "O anfitrião tem outra versão do jogo",
          "A sessão está cheia", "{} removeu você da sessão", "{} saiu da sessão", "Aguardando o anfitrião", "O anfitrião não responde", "Sem conexão: {}", "Entrar de novo: {}",
          "Recebendo o mundo", "Recebendo o mundo: {}%", "Carregando", "Aguardando: {} está escolhendo um jogo salvo", "Aguardando: {} está carregando", "Aguardando: {} está vendo uma cena",
          "{} está começando um novo jogo", "Não foi possível usar o mundo do anfitrião", "Saia do jogo para aceitar o convite", "Continuar a sessão", "o anfitrião", "O anfitrião"}},
    {19, {"Katılınamıyor: {}", "Steam bekleniyor", "Yanlış katılım kodu", "Kurucunun mod sürümü farklı", "Kurucunun oyun sürümü farklı", "Oturum dolu", "{} seni oturumdan çıkardı",
          "{} oturumdan ayrıldı", "Kurucu bekleniyor", "Kurucu yanıt vermiyor", "Bağlantı yok: {}", "Yeniden katıl: {}", "Dünya alınıyor", "Dünya alınıyor: %{}", "Yükleniyor",
          "Bekleniyor: {} bir kayıt seçiyor", "Bekleniyor: {} oyunu yüklüyor", "Bekleniyor: {} bir sahne izliyor", "{} yeni bir oyuna başlıyor", "Kurucunun dünyası kullanılamadı",
          "Daveti kabul etmek için oyundan çık", "Oturuma devam et", "kurucu", "Kurucu"}},
    {20, {"تعذر الانضمام: {}", "في انتظار Steam", "رمز الانضمام غير صحيح", "لدى المضيف إصدار آخر من التعديل", "لدى المضيف إصدار آخر من اللعبة", "الجلسة ممتلئة", "تمت إزالتك من الجلسة",
          "غادر {} الجلسة", "في انتظار المضيف", "المضيف لا يستجيب", "لا يوجد اتصال: {}", "الانضمام مجددًا: {}", "جارٍ استلام العالم", "جارٍ استلام العالم: {}%", "جارٍ التحميل",
          "في الانتظار: {} يختار ملف حفظ", "في الانتظار: {} يحمّل اللعبة", "في الانتظار: {} يشاهد مشهدًا", "{} يبدأ لعبة جديدة", "تعذر استخدام عالم المضيف", "اخرج من اللعبة لقبول الدعوة",
          "متابعة الجلسة", "المضيف", "المضيف"}},
    {21, {"无法加入：{}", "正在等待 Steam", "加入代码错误", "房主的模组版本不同", "房主的游戏版本不同", "房间已满", "{} 已将你移出房间", "{} 已离开房间", "正在等待房主", "房主没有响应", "与 {} 没有连接",
          "重新加入 {} 的房间", "正在接收世界", "正在接收世界 {}%", "加载中", "正在等待 {} 选择存档", "正在等待 {}：加载中", "正在等待 {}：剧情播放中", "{} 正在开始新游戏", "无法使用房主的世界",
          "请先退出游戏再接受邀请", "继续联机游戏", "房主", "房主"}},
    {23, {"Nem lehet csatlakozni: {}", "Várakozás a Steamre", "Hibás csatlakozási kód", "A házigazda a mod más verzióját használja", "A házigazda a játék más verzióját használja",
          "A munkamenet megtelt", "{} eltávolított téged", "{} kilépett a munkamenetből", "Várakozás a házigazdára", "A házigazda nem válaszol", "Nincs kapcsolat: {}", "Újracsatlakozás: {}",
          "A világ letöltése", "A világ letöltése: {}%", "Betöltés", "Várakozás: {} mentést választ", "Várakozás: {} játékot tölt be", "Várakozás: {} jelenetet néz", "{} új játékot kezd",
          "A házigazda világa nem használható", "Lépj ki a játékból a meghívás elfogadásához", "Munkamenet folytatása", "a házigazda", "A házigazda"}},
    {24, {"Nelze se připojit: {}", "Čekání na Steam", "Nesprávný kód pro připojení", "Hostitel má jinou verzi modu", "Hostitel má jinou verzi hry", "Relace je plná", "Byli jste odebráni z relace",
          "{} už není v relaci", "Čekání na hostitele", "Hostitel neodpovídá", "Bez spojení: {}", "Znovu se připojit: {}", "Stahování světa", "Stahování světa: {} %", "Načítání",
          "Čekání: {} vybírá uloženou hru", "Čekání: {} načítá hru", "Čekání: {} sleduje scénu", "{} začíná novou hru", "Svět hostitele nelze použít",
          "Chcete-li přijmout pozvánku, ukončete hru", "Pokračovat v relaci", "hostitel", "Hostitel"}},
    {25, {"Αδύνατη η συμμετοχή: {}", "Αναμονή για το Steam", "Λάθος κωδικός συμμετοχής", "Ο οικοδεσπότης έχει άλλη έκδοση του mod", "Ο οικοδεσπότης έχει άλλη έκδοση του παιχνιδιού",
          "Η συνεδρία είναι πλήρης", "Αφαιρεθήκατε από τη συνεδρία", "Εκτός συνεδρίας: {}", "Αναμονή για τον οικοδεσπότη", "Ο οικοδεσπότης δεν απαντά", "Χωρίς σύνδεση: {}",
          "Συμμετοχή ξανά: {}", "Λήψη του κόσμου", "Λήψη του κόσμου: {}%", "Φόρτωση", "Αναμονή: {} επιλέγει αποθηκευμένο παιχνίδι", "Αναμονή: {} φορτώνει το παιχνίδι",
          "Αναμονή: {} παρακολουθεί μια σκηνή", "{} ξεκινά νέο παιχνίδι", "Ο κόσμος του οικοδεσπότη δεν μπορεί να χρησιμοποιηθεί", "Κλείστε το παιχνίδι για να δεχτείτε την πρόσκληση",
          "Συνέχεια της συνεδρίας", "ο οικοδεσπότης", "Ο οικοδεσπότης"}},
};

// language: 0 = not known yet. Another kind of Chinese or English has the words of its own kind; one the game has no texts for is English.
inline std::string Text(int language, Said line, const std::string& what = {}) {
    if (language == 26) language = 21;
    const Words* w = kWords;
    for (const Words& x : kWords) if (x.language == language) w = &x;
    std::string s = w->line[static_cast<int>(line)];
    if (const std::size_t at = s.find("{}"); at != s.npos) s.replace(at, 2, what);
    return s;
}

} // namespace st2::title
