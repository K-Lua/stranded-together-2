// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// What needs no game to be decided about how a friend is and what he is doing: tests/status_tests.cpp.
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "../types.hpp"

namespace st2::friends {

// ---- how he is: his own game says it, and only when it changes
constexpr u8 kFull = 32;                        // health and stamina in steps of their most: fine enough for a line, and seldom a new one
enum class Lies : u8 { no, unconscious, asleep, resting };
#pragma pack(push, 1)
struct VitalsWire {
    u8 health = kFull, stamina = kFull;
    Lies lies = Lies::no;
    bool operator==(const VitalsWire&) const = default;
};
#pragma pack(pop)

// Never 0 for one who has something left, and never full for one who lacks something that counts.
inline u8 Steps(float now, float most) {
    if (!std::isfinite(now) || !std::isfinite(most) || most <= 0) return kFull;
    if (now <= 0) return 0;
    return static_cast<u8>(std::clamp(static_cast<int>(std::lround(now / most * kFull)), 1, static_cast<int>(kFull)));
}
// The words of the game's action flags, by number.
inline bool Flag(const u32* words, unsigned n) { return words[n / 32] >> n % 32 & 1; }
inline Lies LiesBy(const u32* words) {
    return Flag(words, 238) || Flag(words, 239) ? Lies::unconscious : Flag(words, 119) || Flag(words, 120) ? Lies::asleep : Flag(words, 118) ? Lies::resting : Lies::no;
}

// ---- what is said about him: one thing, and nothing while he simply walks about
enum class Sign : u8 { none, unconscious, dead, seam, loading, travel, scene, room, training, spring, photo, terminal, ring, menu, asleep, resting, exhausted, count };
inline Sign SignOf(const PresenceWire& p, const VitalsWire& v) {
    const auto bit = [&](unsigned n) { return p.bits[n >> 6] >> (n & 63) & 1; };
    const auto any = [&](auto... n) { return (bit(n) || ...); };
    switch (static_cast<Phase>(p.phase)) {
        case Phase::world: break;
        case Phase::loading: return bit(13) ? Sign::travel : Sign::loading;
        case Phase::cutscene: return Sign::scene;
        case Phase::room: return Sign::room;
        case Phase::dead: return bit(10) ? Sign::seam : Sign::dead;
        default: return Sign::none;
    }
    if (v.lies == Lies::unconscious || any(15u, 42u)) return Sign::unconscious;
    if (any(55u, 69u, 84u)) return Sign::training;
    if (bit(27)) return Sign::spring;
    if (bit(77)) return Sign::photo;
    if (any(0u, 1u, 83u)) return Sign::terminal;
    if (bit(5)) return Sign::ring;
    if (any(2u, 4u, 45u)) return Sign::menu;    // pause, cargo, signs
    if (v.lies == Lies::asleep) return Sign::asleep;
    if (v.lies == Lies::resting || bit(39)) return Sign::resting;      // or waits for the end of the rain in a shelter
    return v.stamina <= kFull / 16 ? Sign::exhausted : Sign::none;
}
// A menu opened and closed again is not worth a word, and a label that changes all the time cannot be read. Who falls is said at once.
class Steady {
public:
    static constexpr u64 kHold = 600;
    Sign Take(Sign s, u64 now) {
        if (s != next_) { next_ = s; since_ = now; }
        if (next_ != shown_ && (next_ == Sign::unconscious || next_ == Sign::dead || now - since_ >= kHold)) shown_ = next_;
        return shown_;
    }
private:
    Sign shown_ = Sign::none, next_ = Sign::none;
    u64 since_ = 0;
};

// ---- the thin line below his name: whole and blue as long as nothing is wrong, red and as long as his health when he is hurt, blue and as long
// as his stamina when that runs out
struct Life {
    float full = 1;
    bool red = false;
    bool operator==(const Life&) const = default;
};
constexpr u8 kHurt = kFull * 3 / 4, kTired = kFull / 3;
inline Life LifeOf(const VitalsWire& v) {
    if (v.health <= kHurt) return {std::max(static_cast<float>(v.health) / kFull, 0.06f), true};
    if (v.stamina <= kTired) return {std::max(static_cast<float>(v.stamina) / kFull, 0.06f), false};
    return {};
}

// ---- likes: a gesture, so a player can be liked again and again, but not without end
constexpr int kLikeMost = 100;                  // in one go; the game itself stops at 1000
constexpr u64 kLikeAgain = 30000;               // until the same friend can be liked anew
// The game draws a counter over all that can be liked. So only one friend is: the nearest, close by, and while both stand; on the way together nobody is.
class Stands {
public:
    bool Now(const double (&pos)[3], u64 now) {
        if (std::hypot(pos[0] - at_[0], pos[1] - at_[1], pos[2] - at_[2]) > 0.3) { std::copy_n(pos, 3, at_); since_ = now; }
        return now - since_ >= 700;
    }
private:
    double at_[3]{1e9, 0, 0};
    u64 since_ = 0;
};
constexpr int kNoOne = -1;
struct Near { int id; double metres; bool stands; };
inline int LikeWhom(const std::vector<Near>& all, int now, bool liking, bool i_stand) {
    int best = kNoOne;
    double least = 5;
    for (const Near& n : all) {
        if (n.id == now && liking && n.metres < 8) return now;      // what was begun is brought to its end
        const double metres = n.metres - (n.id == now ? 0.5 : 0);   // two at the same distance do not take turns
        if (i_stand && n.stands && metres < least) { least = metres; best = n.id; }
    }
    return best;
}
class Heard {                                   // of one other player: whatever his game sends, this one is not flooded
public:
    bool Take(u64 now) {
        if (last_ && now - last_ < kLikeAgain / 2) return false;
        last_ = now;
        return true;
    }
private:
    u64 last_ = 0;
};

// ---- in words. The game's own ones wherever its texts have them; "loading" is in title_text.hpp.
struct Words { int language; const char *unconscious, *dead, *seam, *travel, *scene, *room, *training, *spring, *photo, *terminal, *ring, *menu, *asleep, *resting, *exhausted; };
inline constexpr Words kWords[] = {
    {1, "Unconscious", "Dead", "The Seam", "Traveling", "Cutscene", "Private Room", "VR Training", "Hot Spring", "Photo Mode", "Delivery Terminal", "Ring Terminal", "Menu", "Sleeping", "Resting", "Exhausted"},
    {2, "Inconscient", "Mort", "L'Abysse", "En voyage", "Cinématique", "Chambre privée", "Entraînement en réalité virtuelle", "Source chaude", "Mode Photo", "Terminal de livraison", "Bague-terminal", "Menu", "Endormi", "Repos", "Épuisé"},
    {3, "Inconsciente", "Muerto", "La Grieta", "De viaje", "Escena", "Sala privada", "Entrenamiento de RV", "Aguas termales", "Modo Foto", "Terminal de envíos", "Terminal de anillo", "Menú", "Durmiendo", "Descanso", "Agotado"},
    {4, "Bewusstlos", "Tot", "Die Fuge", "Auf Reisen", "Szene", "Privater Raum", "VR-Training", "Heiße Quelle", "Fotomodus", "Lieferterminal", "Ringterminal", "Menü", "Schlafend", "Ausruhen", "Erschöpft"},
    {5, "Privo di sensi", "Morto", "L'Abisso", "In viaggio", "Scena", "Stanza privata", "Addestramento VR", "Sorgente termale", "Modalità Foto", "Terminale delle consegne", "Terminale anello", "Menu", "Addormentato", "Riposo", "Esausto"},
    {6, "Bewusteloos", "Dood", "De Zoom", "Op reis", "Scène", "Privéruimte", "VR-training", "Warmwaterbron", "Fotomodus", "Terminal", "Ringterminal", "Menu", "Slapen", "Uitrusten", "Uitgeput"},
    {7, "Inconsciente", "Morto", "A Junção", "Em viagem", "Cena", "Quarto privado", "Treino de RV", "Termas", "Modo de fotografia", "Terminal de entregas", "Terminal anelar", "Menu", "A dormir", "Descansar", "Exausto"},
    {8, "失去意識", "死亡", "交界", "移動中", "劇情播放中", "私人間", "VR訓練", "溫泉", "攝影模式", "集貨終端機", "終端戒", "選單", "睡覺", "休息", "精疲力竭"},
    {9, "의식 불명", "사망", "경계", "이동 중", "장면 재생 중", "프라이빗룸", "VR 훈련", "온천", "포토 모드", "배송 단말기", "링 단말기", "메뉴", "수면", "휴식", "탈진"},
    {10, "Без сознания", "Смерть", "Шов", "В пути", "Сцена", "Личное помещение", "VR-тренировка", "Горячий источник", "Фоторежим", "Терминал доставки", "Мини-терминал", "Меню", "Сон", "Отдых", "Без сил"},
    {11, "Utrata przytomności", "Śmierć", "Skraj", "W podróży", "Scena", "Kwatera", "Trening VR", "Gorące źródło", "Tryb fotograficzny", "Terminal dostaw", "Terminal sygnetowy", "Menu", "Sen", "Odpoczynek", "Wyczerpanie"},
    {16, "意識不明", "死亡", "結び目", "移動中", "シーン再生中", "プライベート・ルーム", "VR訓練", "温泉", "フォトモード", "配送端末", "Ring Terminal", "メニュー", "睡眠中", "休憩", "疲労困憊"},
    {17, "Inconsciente", "Muerto", "La Unión", "De viaje", "Escena", "Habitación privada", "Entrenamiento de RV", "Aguas termales", "Modo fotografía", "Terminal de envío", "Terminal de anillo", "Menú", "Dormido", "Descansar", "Agotado"},
    {18, "Inconsciente", "Morto", "A Emenda", "Viajando", "Cena", "Quarto Privado", "Treino em RV", "Fonte Termal", "Modo Foto", "Terminal de Entrega", "Terminal Anelar", "Menu", "Dormindo", "Descansando", "Exausto"},
    {19, "Baygın", "Ölü", "Derz", "Yolculukta", "Ara sahne", "Kişisel Oda", "Poligon", "Kaplıca", "Fotoğraf Modu", "Teslimat Terminali", "Yüzük Terminal", "Menü", "Uyuyor", "Dinleniyor", "Bitkin"},
    {20, "فاقد الوعي", "ميت", "المفترق", "في رحلة", "مشهد", "الغرفة الخاصة", "تدريب الواقع الافتراضي", "ينبوع ساخن", "وضع الصور", "محطة توصيل", "خاتم وحدة الاتصال", "قائمة", "ينام", "استراحة", "منهك"},
    {21, "失去意识", "死亡", "冥滩边界", "移动中", "剧情播放中", "私人套间", "VR训练", "温泉", "照片模式", "集货终端", "终端戒环", "菜单", "睡觉", "休息", "精疲力竭"},
    {23, "Eszméletlen", "Halott", "A Szegély", "Úton", "Jelenet", "Magánszoba", "VR-edzés", "Hőforrás", "Fotómód", "Szállítási terminál", "Gyűrűterminál", "Menü", "Alszik", "Pihen", "Kimerült"},
    {24, "Bezvědomí", "Smrt", "Příbřeží", "Na cestě", "Scéna", "Soukromý pokoj", "VR trénink", "Horký pramen", "Fotorežim", "Dodávkový terminál", "Prstenový terminál", "Nabídka", "Spánek", "Odpočinek", "Vyčerpání"},
    {25, "Χωρίς αισθήσεις", "Θάνατος", "Η Ραφή", "Σε ταξίδι", "Σκηνή", "Ιδιωτικό Δωμάτιο", "Εκπαίδευση VR", "Θερμή Πηγή", "Λειτουργία Φωτογραφίας", "Τερματικό Παράδοσης", "Τερματικό Δακτυλίου", "Μενού", "Ύπνος", "Ανάπαυση", "Εξάντληση"},
};
// "": there is nothing to say, or title_text.hpp says it. language 0: not known yet.
inline const char* WordsFor(int language, Sign s) {
    if (language == 26) language = 21;
    const Words* w = kWords;
    for (const Words& x : kWords) if (x.language == language) w = &x;
    switch (s) {
        case Sign::unconscious: return w->unconscious;
        case Sign::dead: return w->dead;
        case Sign::seam: return w->seam;
        case Sign::travel: return w->travel;
        case Sign::scene: return w->scene;
        case Sign::room: return w->room;
        case Sign::training: return w->training;
        case Sign::spring: return w->spring;
        case Sign::photo: return w->photo;
        case Sign::terminal: return w->terminal;
        case Sign::ring: return w->ring;
        case Sign::menu: return w->menu;
        case Sign::asleep: return w->asleep;
        case Sign::resting: return w->resting;
        case Sign::exhausted: return w->exhausted;
        default: return "";
    }
}
// As the game itself writes a name with something about it: "Custom Marker  g1 - B".
inline std::string With(const std::string& name, const std::string& words) { return words.empty() ? name : name + " - " + words; }

} // namespace st2::friends
