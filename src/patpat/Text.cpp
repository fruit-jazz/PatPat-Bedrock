#include "patpat/Text.h"

#include "mc/locale/I18n.h"
#include "mc/locale/Localization.h"

namespace patpat {

bool isRussianGame() {
    try {
        std::string const& code = getI18n().getCurrentLanguage()->mCode;
        return code.starts_with("ru");
    } catch (...) {
        return false;
    }
}

std::string translateKey(std::string const& key) {
    auto text = getI18n().get(key, nullptr);
    return text == key ? std::string{} : text;
}

} // namespace patpat
