#pragma once
#ifndef IMGUIX_EXAMPLE_CHAT_DEMO_LABELS_HPP
#define IMGUIX_EXAMPLE_CHAT_DEMO_LABELS_HPP

#include <imguix/widgets/chat/chat_state.hpp>

namespace ImGuiX::Example {

/// \brief Provide localized editor and attachment menu strings for both demos.
/// \param russian Use Russian labels and diagnostics.
/// \return Borrowed string literals with static lifetime.
inline Widgets::ChatLabels chatLabels(bool russian) {
    Widgets::ChatLabels result;
    if (russian) {
        result.attach = u8"Прикрепить файл";
        result.remove = u8"Удалить";
        result.send = u8"Отправить";
        result.paste = u8"Вставка";
        result.modes[0] = u8"Авто";
        result.modes[1] = u8"Текст в сообщение";
        result.modes[2] = u8"TXT-файл";
        result.errors[1] = u8"Неподдерживаемый файл или неверный UTF-8";
        result.errors[2] = u8"Файл слишком большой";
        result.errors[3] = u8"Слишком много вложений";
        result.errors[4] = u8"Не удалось сохранить вложение";
        result.errors[5] = u8"Сообщение отклонено";
        result.errors[6] = u8"Не удалось прочитать буфер обмена";
        result.errors[7] = u8"Не удалось открыть выбор файла";
        result.errors[8] = u8"Превышен общий размер вложений";
        result.attachment_actions[0] = u8"Открыть";
        result.attachment_actions[1] = u8"Скопировать содержимое";
        result.attachment_actions[2] = u8"Скопировать ссылку";
        result.attachment_actions[3] = u8"Прикрепить повторно";
        result.attachment_actions[4] = u8"Сохранить как...";
        result.attachment_actions[5] = u8"Сохранить в проект";
    }
    return result;
}

} // namespace ImGuiX::Example
#endif
