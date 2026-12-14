#pragma once
#include "custom_job_catalog.h"
#include "localization.h"

namespace cargo_info {
enum class Key { Trailer, Skills, Missing, Met, Fragile, Valuable, Explosives, Gases, Liquids, Solids, Toxic, Corrosive, Curtain, Van, Fridge, Insulated, Flat, Low, Tank, Chemical, Fuel, Food, Tipper, Container, Logs, Livestock, Silo, Axles, GasTank, Pins, Side, CarCarrier, TruckCarrier, VanCarrier, Glass, Panel, Feed, Chip, Deck, Hopper, Barrier, Frac, Loader, Grinder, Type };
inline const char* Label(Key key,bool russian){
    // Columns follow interface_language::Choice, excluding Auto.
    static constexpr const char* labels[][static_cast<unsigned>(interface_language::Choice::Count)-1]={
        {"Прицеп","Trailer","Naczepa","Návěs","Auflieger","Remolque","Rimorchio","Puspriekabė","Haagis","Прычэп","Причіп","Piekabe","Тіркеме","Чиркегич","Tirkama","Qoşqu","Remorcă","Reboque"}, // Trailer
        {"Навыки","Skills","Umiejętności","Dovednosti","Fähigkeiten","Habilidades","Abilità","Įgūdžiai","Oskused","Навыкі","Навички","Prasmes","Дағдылар","Көндүмдөр","Ko‘nikmalar","Bacarıqlar","Abilități","Habilidades"}, // Skills
        {"Не хватает","Missing","Brakuje","Chybí","Fehlt","Falta","Manca","Trūksta","Puudub","Не хапае","Бракує","Trūkst","Жетіспейді","Жетишпейт","Yetishmaydi","Çatışmır","Lipsește","Falta"}, // Missing
        {"Для груза навыков достаточно","Cargo skill requirements met","Spełniono wymagania ładunku","Požadavky nákladu splněny","Frachtanforderungen erfüllt","Requisitos de carga cumplidos","Requisiti del carico soddisfatti","Krovinio reikalavimai įvykdyti","Veose nõuded täidetud","Для грузу навыкаў дастаткова","Для вантажу навичок достатньо","Kravas prasības izpildītas","Жүкке қажетті дағдылар жеткілікті","Жүккө керектүү көндүмдөр жетиштүү","Yuk uchun ko‘nikmalar yetarli","Yük üçün bacarıqlar kifayətdir","Cerințele mărfii sunt îndeplinite","Requisitos de carga atendidos"}, // Met
        {"Хрупкие грузы","Fragile cargo","Ładunki delikatne","Křehký náklad","Zerbrechliche Fracht","Carga frágil","Carico fragile","Trapūs kroviniai","Õrn veos","Далікатныя грузы","Крихкі вантажі","Trauslas kravas","Сынғыш жүк","Морт жүк","Mo‘rt yuk","Kövrək yük","Marfă fragilă","Carga frágil"}, // Fragile
        {"Дорогостоящие грузы","High value cargo","Cenne ładunki","Cenný náklad","Wertvolle Fracht","Carga valiosa","Carico di valore","Vertingi kroviniai","Väärtuslik veos","Каштоўныя грузы","Дорогі вантажі","Vērtīgas kravas","Бағалы жүк","Баалуу жүк","Qimmatbaho yuk","Qiymətli yük","Marfă valoroasă","Carga valiosa"}, // Valuable
        {"Взрывчатые вещества","Explosives","Materiały wybuchowe","Výbušniny","Explosivstoffe","Explosivos","Esplosivi","Sprogmenys","Lõhkeained","Выбуховыя рэчывы","Вибухові речовини","Sprāgstvielas","Жарылғыш заттар","Жарылуучу заттар","Portlovchi moddalar","Partlayıcı maddələr","Explozivi","Explosivos"}, // Explosives
        {"Газы","Gases","Gazy","Plyny","Gase","Gases","Gas","Dujos","Gaasid","Газы","Гази","Gāzes","Газдар","Газдар","Gazlar","Qazlar","Gaze","Gases"}, // Gases
        {"Легковоспламеняющиеся жидкости","Flammable liquids","Ciecze łatwopalne","Hořlavé kapaliny","Entzündbare Flüssigkeiten","Líquidos inflamables","Liquidi infiammabili","Degieji skysčiai","Tuleohtlikud vedelikud","Гаручыя вадкасці","Займисті рідини","Uzliesmojoši šķidrumi","Жанғыш сұйықтықтар","Күйүүчү суюктуктар","Yonuvchan suyuqliklar","Yanan mayelər","Lichide inflamabile","Líquidos inflamáveis"}, // Liquids
        {"Легковоспламеняющиеся твёрдые вещества","Flammable solids","Łatwopalne ciała stałe","Hořlavé pevné látky","Entzündbare Feststoffe","Sólidos inflamables","Solidi infiammabili","Degios kietosios medžiagos","Tuleohtlikud tahked ained","Гаручыя цвёрдыя рэчывы","Займисті тверді речовини","Uzliesmojošas cietās vielas","Жанғыш қатты заттар","Күйүүчү катуу заттар","Yonuvchan qattiq moddalar","Yanan bərk maddələr","Solide inflamabile","Sólidos inflamáveis"}, // Solids
        {"Токсичные вещества","Toxic substances","Substancje trujące","Toxické látky","Giftige Stoffe","Sustancias tóxicas","Sostanze tossiche","Toksiškos medžiagos","Mürgised ained","Таксічныя рэчывы","Токсичні речовини","Toksiskas vielas","Улы заттар","Уулуу заттар","Zaharli moddalar","Zəhərli maddələr","Substanțe toxice","Substâncias tóxicas"}, // Toxic
        {"Едкие вещества","Corrosives","Substancje żrące","Žíraviny","Ätzende Stoffe","Corrosivos","Corrosivi","Ėsdinančios medžiagos","Söövitavad ained","Едкія рэчывы","Їдкі речовини","Kodīgas vielas","Күйдіргіш заттар","Жегич заттар","O‘yuvchi moddalar","Aşındırıcı maddələr","Substanțe corozive","Corrosivos"}, // Corrosive
        {"Шторный","Curtainsider","Firanka","Plachtový","Gardinenauflieger","Lona","Centinato","Užuolaidinis","Külgkardinatega","Шторны","Шторний","Aizkaru","Перделі","Пардалуу","Pardali","Pərdəli","Prelată","Cortina"}, // Curtain
        {"Фургон","Dry van","Furgon","Skříňový","Koffer","Furgón","Furgonato","Furgonas","Furgoon","Фургон","Фургон","Furgons","Фургон","Фургон","Furgon","Furqon","Furgon","Baú"}, // Van
        {"Рефрижератор","Refrigerated","Chłodnia","Chladírenský","Kühlauflieger","Frigorífico","Frigorifero","Šaldytuvas","Külmik","Рэфрыжэратар","Рефрижератор","Refrižerators","Рефрижератор","Рефрижератор","Refrijerator","Soyuducu","Frigorifică","Frigorífico"}, // Fridge
        {"Изотермический","Insulated","Izoterma","Izotermický","Isoliert","Isotérmico","Isotermico","Izoterminis","Isotermiline","Ізатэрмічны","Ізотермічний","Izotermisks","Изотермиялық","Изотермиялык","Izotermik","İzotermik","Izotermă","Isotérmico"}, // Insulated
        {"Платформа","Flatbed","Platforma","Plošina","Plattform","Plataforma","Pianale","Platforma","Platvorm","Платформа","Платформа","Platforma","Платформа","Платформа","Platforma","Platforma","Platformă","Plataforma"}, // Flat
        {"Низкорамный трал","Low loader","Niskopodwoziowa","Podvalník","Tieflader","Góndola","Pianale ribassato","Žemagrindė","Madalhaagis","Нізкарамны трал","Низькорамний трал","Zemā platforma","Төмен рамалы трал","Жапыз трал","Past platforma","Alçaq platforma","Platformă joasă","Prancha rebaixada"}, // Low
        {"Цистерна","Tanker","Cysterna","Cisterna","Tankauflieger","Cisterna","Cisterna","Cisterna","Tsistern","Цыстэрна","Цистерна","Cisterna","Цистерна","Цистерна","Sisterna","Sisterna","Cisternă","Cisterna"}, // Tank
        {"Химическая цистерна","Chemical tanker","Cysterna chemiczna","Chemická cisterna","Chemietank","Cisterna química","Cisterna chimica","Chemijos cisterna","Kemikaalitsistern","Хімічная цыстэрна","Хімічна цистерна","Ķīmiskā cisterna","Химиялық цистерна","Химиялык цистерна","Kimyoviy sisterna","Kimyəvi sisterna","Cisternă chimică","Cisterna química"}, // Chemical
        {"Топливная цистерна","Fuel tanker","Cysterna paliwowa","Palivová cisterna","Kraftstofftank","Cisterna de combustible","Cisterna carburante","Degalų cisterna","Kütusetsistern","Паліўная цыстэрна","Паливна цистерна","Degvielas cisterna","Жанармай цистернасы","Күйүүчү май цистернасы","Yoqilg‘i sisternasi","Yanacaq sisterni","Cisternă combustibil","Cisterna de combustível"}, // Fuel
        {"Пищевая цистерна","Food tanker","Cysterna spożywcza","Potravinářská cisterna","Lebensmitteltank","Cisterna alimentaria","Cisterna alimentare","Maisto cisterna","Toidutsistern","Харчовая цыстэрна","Харчова цистерна","Pārtikas cisterna","Азық-түлік цистернасы","Азык-түлүк цистернасы","Oziq-ovqat sisternasi","Qida sisterni","Cisternă alimentară","Cisterna alimentar"}, // Food
        {"Самосвал","Tipper","Wywrotka","Sklápěč","Kipper","Volquete","Ribaltabile","Savivartis","Kallur","Самазвал","Самоскид","Pašizgāzējs","Самосвал","Самосвал","Samosval","Özüboşaldan","Basculantă","Basculante"}, // Tipper
        {"Контейнеровоз","Container chassis","Podkontenerowa","Kontejnerový","Containerchassis","Portacontenedores","Portacontainer","Konteinervežis","Konteinerhaagis","Кантэйнеравоз","Контейнеровоз","Konteinervedējs","Контейнер тасығыш","Контейнер ташуучу","Konteyner tashuvchi","Konteyner daşıyıcısı","Portcontainer","Porta-contentores"}, // Container
        {"Лесовоз","Log trailer","Do drewna","Na dřevo","Holztransporter","Maderero","Portatronchi","Miškovežis","Metsaveohaagis","Лесавоз","Лісовоз","Kokvedējs","Ағаш тасығыш","Жыгач ташуучу","Yog‘och tashuvchi","Ağac daşıyıcısı","Forestieră","Madeireiro"}, // Logs
        {"Скотовоз","Livestock","Do zwierząt","Na dobytek","Viehtransporter","Ganadero","Bestiame","Gyvulių","Loomaveohaagis","Жывёлавоз","Скотовоз","Lopvedējs","Мал тасығыш","Мал ташуучу","Chorva tashuvchi","Heyvan daşıyıcısı","Animale","Gado"}, // Livestock
        {"Цистерна для сыпучих грузов","Silo","Silos","Silo","Silo","Silo","Silo","Siloso cisterna","Silo","Сіласная цыстэрна","Силосна цистерна","Siloss","Силос","Силос","Silos","Silos","Siloz","Silo"}, // Silo
        {"оси","axles","osie","nápravy","Achsen","ejes","assi","ašys","telge","восі","осі","asis","ось","ок","o‘q","ox","axe","eixos"}, // Axles
        {"Газовая цистерна","Gas Tank","Cysterna gazowa","Plynová cisterna","Gastank","Cisterna de gases","Cisterna per gas","Dujų cisterna","Gas Tank","Газавая цыстэрна","Газова цистерна","Gas Tank","Газ цистернасы","Газ цистернасы","Gaz sisternasi","Qaz sisterni","Cisternă Gaz","Cisterna de Gás"}, // GasTank
        {"Контейнерная платформа","Floor with Container Pins","Platforma z zaczepami na kontener","Podlaha s úchyty pro kontejner","Flachbett mit Containerbolzen","Plataforma, anclajes para contenedores","Pianale con perni per container","Grindys su konteinerių tvirtinimais","Floor with Container Pins","Кантэйнерная платформа","Платформа з контейнерними фітингами","Floor with Container Pins","Контейнерлік платформа","Контейнер платформасы","Konteyner platformasi","Konteyner platforması","Platformă cu Bolţuri pentru Container","Chão com Pinos de Contentor"}, // Pins
        {"Бортовая платформа","Drop Side","Skrzynia","Boční otevírání","Flachbett, Dropside","Plataforma, laterales abatibles","Sponda laterale","Nuleidžiamas šonas","Drop Side","Бартавая платформа","Платформа з відкидними бортами","Drop Side","Бортты платформа","Борттуу платформа","Bortli platforma","Bortlu platforma","Oblon Lateral","Painel Lateral Amovível"}, // Side
        {"Автовоз","Car Transporter","Do przewozu samochodów","Přepravník aut","Autotransporter","Portavehículos ligero","Bisarca","Priekaba automobiliams","Autotransporter","Аўтавоз","Напівпричіп для автомобілів","Car Transporter","Автотасығыш","Унаа ташуучу","Avtotashuvchi","Avtomobil daşıyıcısı","Transportor Autovehicule","Transporte de Carros"}, // CarCarrier
        {"Грузовой автовоз","Truck Transporter","Do przewozu ciężarówek","Přepravník tahačů","Lkw-Transporter","Portavehículos pesado","Trasporto trattori stradali","Sunkvežimių transporteris","Veokitransporter","Грузавы аўтавоз","Напівпричіп для вантажівок","Truck Transporter","Жүк көлігін тасығыш","Жүк унаа ташуучу","Yuk mashinasi tashuvchi","Yük maşını daşıyıcısı","Transportor camioane","Transporte de Camiões"}, // TruckCarrier
        {"Автовоз для лёгких грузовиков","Van Transporter","Laweta","Přepravník dodávek","Nfz-Transporter","Portavehículos medio","Trasporto furgoni","Furgonų transporteris","Kaubiku transportija","Аўтавоз для фургонаў","Причіп для мікроавтобусів ","Van Transporter","Фургон тасығыш","Фургон ташуучу","Furgon tashuvchi","Furqon daşıyıcısı","Transportor Dubiţe","Transporte de Carrinhas"}, // VanCarrier
        {"Стекловоз","Glass Trailer","Do przewozu szkła","Návěs pro přepravu skla","Glasauflieger","Portavidrios","Rimorchio per vetro","Stiklo priekaba","Klaasihaagis","Шклавоз","Напівпричіп для скла","Glass Trailer","Шыны тасығыш","Айнек ташуучу","Shisha tashuvchi","Şüşə daşıyıcısı","Transportor Sticlă","Reboque Para Vidro"}, // Glass
        {"Панелевоз","Panel Transporter","Do przewozu paneli","Přepravník panelů","Tieflader","Portapaneles","Trasporto pannelli","Plokščių transporteris","Paneelihaagis","Панэлевоз","Панелевіз","Panel Transporter","Панель тасығыш","Панель ташуучу","Panel tashuvchi","Panel daşıyıcısı","Transportor panouri","Transporte de Painéis"}, // Panel
        {"Кормовоз","Bulk Feed","Silosowa","Návěs pro přepravu krmiva","Bulk Feed","Cisterna de piensos a granel","Materiale sfuso","Siloso cisterna","Kuivsööt","Кормавоз","Кормовоз","Bulk Feed","Жем тасығыш","Тоют ташуучу","Yem tashuvchi","Yem daşıyıcısı","Remorcă Mărfuri Vrac","Cisterna"}, // Feed
        {"Щеповоз","Chip Van","Objętościowa","Valník na sypké zboží","Chip Van","Astillero","Rimorchio detriti","Skiedrų priekaba","Hakkeveok","Шчэпавоз","Щеповоз","Chip Van","Жоңқа тасығыш","Жыгач таарындысын ташуучу","Payraha tashuvchi","Yonqar daşıyıcısı","Remorcă pentru Aşchii","Roulote"}, // Chip
        {"Низкая платформа","Dropdeck","Obn. platforma","Snížený plochý návěs","Dropdeck","Plataforma rebajada","Pianale ribassato","Žemadenis","Dropdeck","Нізкая платформа","Низька платформа","Dropdeck","Төмен платформа","Жапыз платформа","Past platforma","Alçaq platforma","Dropdeck","Plataforma baixa"}, // Deck
        {"Хоппер","Hopper","Do przewozu ziarna","Návěs pro přepravu obilí","Hopper","Tolva","Tramoggia","Birių produktų priekaba","Põhjaluuk","Хопер","Хоппер","Hopper","Хоппер","Хоппер","Xopper","Hopper","Buncăr","Reboque de tremonha"}, // Hopper
        {"Мобильный барьер","Mobile Barrier","Przenośna bariera","Mobilní bariéra","Mobile Absperrung","Barrera móvil","Barriera mobile","Keičiami barjerai","Mobiilne tõkis","Мабільны бар'ер","Мобільний Бар'єр ","Mobile Barrier","Жылжымалы бөгет","Көчмө тосмо","Ko‘chma to‘siq","Mobil maneə","Barieră Mobilă","Barreira Móvel"}, // Barrier
        {"Цистерна-контейнер","Frac Tank","Zbiorniko-naczepa","Frakovací nádrž","Frac-Tank","Tanque de fracking","Serbatoio mobile","Frekingo cisterna","Vedelikkonteiner","Цыстэрна-кантэйнер","Контейнер ГРП","Frac Tank","Цистерна-контейнер","Цистерна-контейнер","Sisterna-konteyner","Çən-konteyner","Rezervor pentru Fracturare","Cisterna de Fraturamento"}, // Frac
        {"Кран-манипулятор","Knuckleboom Loader","Ładowarka typu Knuckleboom","Kloubový jeřáb","Forstkran","Grúa hidráulica de nudillo","Caricatore con braccio articolato","Rąstų krovėjas","Metsaveo veok","Кран-маніпулятар","Кран-маніпулятор","Knuckleboom Loader","Манипулятор кран","Манипулятор кран","Manipulyator kran","Manipulyator kran","Încărcător cu Braţ Articulat","Carregador Knuckleboom"}, // Loader
        {"Дробилка","Tub Grinder","Rębak","Štěpkovač","Forsthäcksler","Trituradora de tolva","Vasca trituratrice","Smulkintuvas","Toruhöövel","Драбілка","Дробарка","Tub Grinder","Ұсатқыш","Майдалагыч","Maydalagich","Xırdalayıcı","Tocător cu Tub","Cortador de Troncos"}, // Grinder
        {"Тип","Type","Typ","Typ","Typ","Tipo","Tipo","Tipas","Tüüp","Тып","Тип","Tips","Түрі","Түрү","Tur","Növ","Tip","Tipo"}, // Type
    };
    const auto language=localization::active.load();
    unsigned index=static_cast<unsigned>(language);
    if(index<=2 && russian) index=1;
    if(!index || index>=static_cast<unsigned>(interface_language::Choice::Count))index=2;
    return labels[static_cast<unsigned>(key)][index-1];
}
inline void Append(std::string& list,const std::string& value){
    if(!list.empty()) list+=", ";
    list+=value;
}
inline std::string Bodies(const std::string& ids,bool russian){
    static const std::map<std::string,Key> types{
        {"curtainside",Key::Curtain},{"curtainsider",Key::Curtain},{"dryvan",Key::Van},
        {"box",Key::Van},{"reefer",Key::Fridge},{"refrigerated",Key::Fridge},{"insulated",Key::Insulated},
        {"flatbed",Key::Flat},{"lowbed",Key::Low},{"lowboy",Key::Low},{"lowloader",Key::Low},
        {"tanker",Key::Tank},{"tank",Key::Tank},{"chemical",Key::Chemical},{"chemtank",Key::Chemical},
        {"fueltank",Key::Fuel},{"fuel_tank",Key::Fuel},{"foodtank",Key::Food},{"food_tank",Key::Food},
        {"tipper",Key::Tipper},{"dumper",Key::Tipper},{"container",Key::Container},
        {"cont_carrier",Key::Container},{"log",Key::Logs},{"logs",Key::Logs},{"logger",Key::Logs},
        {"livestock",Key::Livestock},{"silo",Key::Silo},
        {"gastank",Key::GasTank},
        {"flatbed_cont",Key::Pins},
        {"flatbed_brck",Key::Side},
        {"_paneassglss",Key::Glass},
        {"_gls_lergled",Key::Glass},
        {"_paneoorflls",Key::Panel},
        {"_paneallwals",Key::Panel},
        {"bulkfeed",Key::Feed},
        {"chipvan",Key::Chip},
        {"dropdeck",Key::Deck},
        {"hopper",Key::Hopper},
        {"_mbtmbbt",Key::Barrier},
        {"_kb_lderkber",Key::Loader},
        {"_tub_dertuer",Key::Grinder},
        {"_oversize",Key::Low},
        {"_lowboatboat",Key::Low},
        {"_car_ansca_d",Key::CarCarrier},
        {"_car_ansca_f",Key::CarCarrier},
        {"_car_anscabe",Key::CarCarrier},
        {"_car_anscafr",Key::CarCarrier},
        {"_car_anscagr",Key::CarCarrier},
        {"_car_anscait",Key::CarCarrier},
        {"_car_anscaix",Key::CarCarrier},
        {"_car_anscall",Key::CarCarrier},
        {"_car_anscat1",Key::CarCarrier},
        {"_car_anscatv",Key::CarCarrier},
        {"_car_ansmoos",Key::CarCarrier},
        {"_car_ansvors",Key::CarCarrier},
        {"_frack_bfrnk",Key::Frac},
        {"_frack_gfrnk",Key::Frac},
        {"_frack_rfrnk",Key::Frac},
        {"_frack_yfrnk",Key::Frac},
        {"_scs_45rdran",Key::Van},
        {"_scs_45rreed",Key::Fridge},
        {"_scs_53fdran",Key::Van},
        {"_scs_53freed",Key::Fridge},
        {"_scs_l43funk",Key::Fuel},
        {"_scs_l53funk",Key::Fuel},
        {"_tranackkw80",Key::TruckCarrier},
        {"_tranackpt79",Key::TruckCarrier},
        {"_tranitekw80",Key::TruckCarrier},
        {"_tranitept79",Key::TruckCarrier},
        {"_tranlowkw80",Key::TruckCarrier},
        {"_tranlowpt79",Key::TruckCarrier},
        {"_tranluekw80",Key::TruckCarrier},
        {"_tranluept79",Key::TruckCarrier},
        {"_tranredkw80",Key::TruckCarrier},
        {"_tranredpt79",Key::TruckCarrier},
        {"_tranredws9x",Key::TruckCarrier},
        {"_trucanscans",Key::TruckCarrier},
        {"_trucansdatr",Key::TruckCarrier},
        {"_trucanshotr",Key::TruckCarrier},
        {"_trucanspigr",Key::TruckCarrier},
        {"_trucanssctr",Key::TruckCarrier},
        {"_trucansvavt",Key::TruckCarrier},
        {"_trucansvotr",Key::TruckCarrier},
        {"_van__focav2",Key::VanCarrier},
        {"_van_anscag2",Key::VanCarrier},
        {"_van_anscat2",Key::VanCarrier},
        {"_van_anscatt",Key::VanCarrier},
        {"_van_anscaup",Key::VanCarrier},
        {"_van_anscauv",Key::VanCarrier},
        {"_van_ansvafd",Key::VanCarrier},
        {"_van_ansvaid",Key::VanCarrier},
    };
    static const std::map<std::string,const char*> models{
        {"_ffb_t35ff35","Feldbinder EUT"},
        {"_ffb_p60ff60","Feldbinder KIP"},
        {"_ffb_r22ff22","Feldbinder TSA ADR"},
        {"_ffb_m32ff32","Feldbinder TSA LM"},
        {"_boxlboxkrox","Krone Box Liner"},
        {"_coolr17krol","Krone Cool Liner"},
        {"_profr17krfi","Krone Profi Liner"},
        {"_profebmkrib","Krone Profi Liner BM"},
    };
    std::string result;
    std::set<Key> seen;
    for(std::size_t start=0;start<ids.size();){
        auto end=ids.find(',',start);
        auto token=ids.substr(start,end-start);
        auto type=types.find(token);
        // EU Trailer Pack, BROSHUIS container chassis.
        if(token=="broshcp2ax" || token=="broshcp3ax"){
            Append(result,std::string(Label(Key::Container,russian))+" BROSHUIS ("+
                (token=="broshcp2ax"?"2 ":"3 ")+Label(Key::Axles,russian)+", 20')");
        }else if(token=="broshcp2con" || token=="lvzbody"){
            Append(result,std::string(Label(Key::Container,russian))+" BROSHUIS 2CONnect"+
                (token=="broshcp2con"?" (40')":" (20'/40')"));
        }else if(auto model=models.find(token);model!=models.end())Append(result,model->second);
        else if(type==types.end())Append(result,std::string(Label(Key::Type,russian))+" "+token);
        else if(seen.insert(type->second).second)Append(result,Label(type->second,russian));
        if(end==std::string::npos)break;
        start=ids.find_first_not_of(" ",end+1);
    }
    return result;
}
inline std::map<std::string,std::string> CargoLabels(const std::vector<custom_jobs::Cargo>& cargos,bool russian){
    std::map<std::string,std::string> labels;
    std::map<std::string,unsigned> counts;
    for(const auto& cargo:cargos){
        auto& label=labels[cargo.id];
        label=cargo.name.empty()?cargo.id:cargo.name;
        if(!cargo.bodies.empty())label+=" — "+Bodies(cargo.bodies,russian);
        ++counts[label];
    }
    for(auto& [id,label]:labels){
        if(counts.at(label)>1)label+=" ["+(id.compare(0,6,"cargo.")==0?id.substr(6):id)+"]";
    }
    return labels;
}
inline std::string Skills(const custom_jobs::CargoSkills& requirements,bool russian,bool american){
    std::string list;
    if(requirements.adr){
        static const std::map<unsigned,Key> classes{{1,Key::Explosives},{2,Key::Gases},{3,Key::Liquids},
            {4,Key::Solids},{6,Key::Toxic},{8,Key::Corrosive}};
        list=(american?"HAZMAT ":"ADR ")+std::to_string(requirements.adr);
        auto found=classes.find(requirements.adr);
        if(found!=classes.end())list+=" ("+std::string(Label(found->second,russian))+")";
    }
    if(requirements.fragile)Append(list,Label(Key::Fragile,russian));
    if(requirements.valuable)Append(list,Label(Key::Valuable,russian));
    return list;
}
}
