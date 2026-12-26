// This mod's own words in the game's languages. The language is found by asking the game for its "$menu_options_0001_0006" text, which
// differs in every language, and comparing its fingerprint; no game text is kept here. English when none matches.
#pragma once
#include "say.h"
#include <string>

namespace relink {
struct Words {
    const wchar_t* code;
    unsigned long long print;
    const wchar_t *mods, *mods_help, *on, *off, *before, *after, *more_help, *restart, *file, *file_value, *text_help, *not_saved;
    const wchar_t* const* say;
};
inline constexpr Words kWords[] = {
    {L"us", 0x5f23d52938c2d73e, L"Mods", L"Change the settings of your mods.", L"On", L"Off", L"Previous", L"Next", L"Show more choices.",
     L"Takes effect after you restart the game.", L"Settings file", L"Error", L"Change this in the mod's settings file:", L"The change was not saved.", kSayEnglish},
    {L"jp", 0xb68ef82fe169c94e, L"MOD", L"MODの設定を変更します。", L"ON", L"OFF", L"前へ", L"次へ", L"ほかの選択肢を表示します。",
     L"ゲームの再起動後に反映されます。", L"設定ファイル", L"エラー", L"MODの設定ファイルで変更してください：", L"変更を保存できませんでした。", kSayJapanese},
    {L"de", 0x932b97902d15c1a5, L"Mods", L"Ändere die Einstellungen deiner Mods.", L"An", L"Aus", L"Zurück", L"Weiter", L"Weitere Optionen anzeigen.",
     L"Wird nach einem Neustart des Spiels wirksam.", L"Einstellungsdatei", L"Fehler", L"Ändere dies in der Einstellungsdatei der Mod:", L"Die Änderung wurde nicht gespeichert.", kSayGerman},
    {L"fr", 0xc90b35dd499093e1, L"Mods", L"Modifier les paramètres de vos mods.", L"Oui", L"Non", L"Précédent", L"Suivant", L"Afficher d'autres choix.",
     L"Prend effet après le redémarrage du jeu.", L"Fichier de paramètres", L"Erreur", L"À modifier dans le fichier de paramètres du mod :", L"La modification n'a pas été enregistrée.", kSayFrench},
    {L"es", 0x223fadc49afa4312, L"Mods", L"Cambia los ajustes de tus mods.", L"Sí", L"No", L"Anterior", L"Siguiente", L"Muestra más opciones.",
     L"Se aplicará al reiniciar el juego.", L"Archivo de ajustes", L"Error", L"Cámbialo en el archivo de ajustes del mod:", L"No se ha guardado el cambio.", kSaySpanish},
    {L"mx", 0xc08f0bc3bc5d023e, L"Mods", L"Cambia la configuración de tus mods.", L"Sí", L"No", L"Anterior", L"Siguiente", L"Muestra más opciones.",
     L"Se aplicará al reiniciar el juego.", L"Archivo de configuración", L"Error", L"Cámbialo en el archivo de configuración del mod:", L"No se guardó el cambio.", kSaySpanish},
    {L"it", 0x96785479b0f40a01, L"Mod", L"Modifica le impostazioni delle tue mod.", L"Sì", L"No", L"Precedenti", L"Successive", L"Mostra altre opzioni.",
     L"Avrà effetto dopo il riavvio del gioco.", L"File delle impostazioni", L"Errore", L"Modificalo nel file delle impostazioni della mod:", L"La modifica non è stata salvata.", kSayItalian},
    {L"br", 0xfeb3342b76a7cb8a, L"Mods", L"Altere as configurações dos seus mods.", L"Sim", L"Não", L"Anterior", L"Próximo", L"Mostrar mais opções.",
     L"Entra em vigor após reiniciar o jogo.", L"Arquivo de configurações", L"Erro", L"Altere no arquivo de configurações do mod:", L"A alteração não foi salva.", kSayPortuguese},
    {L"kr", 0x847d6a4409e8f22c, L"모드", L"모드 설정을 변경합니다.", L"켜기", L"끄기", L"이전", L"다음", L"다른 항목을 표시합니다.",
     L"게임을 다시 시작하면 적용됩니다.", L"설정 파일", L"오류", L"모드의 설정 파일에서 변경해 주십시오:", L"변경 내용을 저장하지 못했습니다.", kSayKorean},
    {L"cn", 0x3df51fb4ce0ca5c8, L"模组", L"更改模组的设定。", L"开", L"关", L"上一页", L"下一页", L"显示更多选项。",
     L"重新启动游戏后生效。", L"设定文件", L"错误", L"请在模组的设定文件中更改：", L"未能保存更改。", kSayChinese},
    {L"tw", 0x42f529b4d2680eff, L"模組", L"變更模組的設定。", L"開", L"關", L"上一頁", L"下一頁", L"顯示更多選項。",
     L"重新啟動遊戲後生效。", L"設定檔", L"錯誤", L"請在模組的設定檔中變更：", L"未能儲存變更。", kSayTaiwan},
};
inline const Words& WordsFor(const std::wstring& text)
{
    unsigned long long h = 0xcbf29ce484222325;
    for (wchar_t c : text) h = (h ^ c) * 0x100000001b3;
    for (const Words& w : kWords) if (w.print == h) return w;
    return kWords[0];
}
}  // namespace relink
