# Anti-spoofing: защита от показа лица с телефона

В проекте используется несколько независимых сигналов. Это важно: модель живости лица сама по себе может пропустить фотографию на экране, особенно если на экране нет явных бликов или лицо крупно попадает в crop.

1. Ансамбль ONNX-моделей `MiniFASNetV2.onnx` и `MiniFASNetV1SE.onnx` из проекта `yakhyo/face-anti-spoofing`.
2. Контурная эвристика телефона/экрана вокруг найденного лица.
3. Детектор плоского носителя `DisplaySpoofDetector`: большой прямоугольник, темные полосы вокруг лица, яркая панель экрана/фото и противоположные края дисплея.
4. Объектный детектор YOLOX из OpenCV Zoo, который ищет COCO-класс `cell phone` в полном кадре.

Если защита не загрузилась, видеопоток и обычное распознавание не отключаются. В журнале появится предупреждение, а приложение продолжит работу.

## Где лежат файлы

- Основная модель живости: `assets/models/MiniFASNetV2.onnx`
- Вторая модель ансамбля: `assets/models/MiniFASNetV1SE.onnx`
- Модель телефона: `assets/models/object_detection_yolox_2022nov_int8.onnx`
- Код проверки живости: `src/recognition/AntiSpoofingAnalyzer.h`, `src/recognition/AntiSpoofingAnalyzer.cpp`
- Код детектора экрана/фото: `src/recognition/DisplaySpoofDetector.h`, `src/recognition/DisplaySpoofDetector.cpp`
- Код детектора телефона: `src/recognition/PhoneDetector.h`, `src/recognition/PhoneDetector.cpp`
- Подключение к видеопотоку: `src/video/VideoSourceWorker.cpp`
- Настройки: `config/app_config.yaml`, блок `anti_spoofing`

## Настройки

```yaml
anti_spoofing:
  enabled: true
  model_path: "assets/models/MiniFASNetV2.onnx"
  secondary_model_path: "assets/models/MiniFASNetV1SE.onnx"
  phone_model_path: "assets/models/object_detection_yolox_2022nov_int8.onnx"
  spoof_threshold: 0.55
  live_threshold: 0.60
  crop_scale: 2.7
  secondary_crop_scale: 4.0
  screen_check_enabled: true
  screen_threshold: 0.32
  display_detection_enabled: true
  display_threshold: 0.30
  display_search_scale: 7.5
  phone_detection_enabled: true
  phone_confidence_threshold: 0.35
  phone_nms_threshold: 0.45
  phone_face_overlap_threshold: 0.12
  block_spoofed_faces: true
```

Параметры:

- `enabled` - включает всю проверку.
- `model_path` - MiniFASNetV2, crop scale `2.7`.
- `secondary_model_path` - MiniFASNetV1SE, crop scale `4.0`.
- `phone_model_path` - YOLOX-модель для поиска телефона в полном кадре.
- `spoof_threshold` - порог подозрения от модели живости. Ниже значение = строже.
- `live_threshold` - минимальная уверенность, что лицо живое. Выше значение = строже.
- `screen_check_enabled` - включает контурную эвристику телефона/экрана вокруг лица.
- `screen_threshold` - порог контурной эвристики. Ниже значение = строже.
- `display_detection_enabled` - включает поиск плоского носителя: телефон, монитор, планшет, бумажное фото.
- `display_threshold` - порог для плоского носителя. Ниже значение = строже.
- `display_search_scale` - насколько большую область вокруг лица проверять. Большое значение нужно для горизонтального телефона, который занимает почти весь кадр.
- `phone_detection_enabled` - включает объектный детектор телефона.
- `phone_confidence_threshold` - минимальная уверенность YOLOX для класса `cell phone`. Ниже значение = строже, но больше ложных срабатываний.
- `phone_nms_threshold` - порог подавления пересекающихся рамок телефона.
- `phone_face_overlap_threshold` - какая часть рамки лица должна пересекаться с телефоном, чтобы считать это атакой. Также срабатывает, если центр лица находится внутри рамки телефона.
- `block_spoofed_faces` - если `true`, подозрительное лицо не считается распознанным даже при совпадении с базой.

## Как работает блокировка телефона

1. Face detector находит лицо.
2. MiniFASNet проверяет crop лица на живость.
3. Контурная эвристика ищет прямоугольник экрана вокруг лица.
4. `DisplaySpoofDetector` проверяет, не находится ли лицо внутри плоской панели: большого прямоугольника, яркого экрана, темной рамки телефона или бумажного фото.
5. YOLOX ищет телефон во всем кадре.
6. Если найден телефон или плоский носитель рядом с лицом, событие получает статус `spoofing suspected`, а совпадение с человеком блокируется.

В сообщении события будут проценты `spoof`, `live`, `screen`, `display`, `phone`. Если сработал плоский носитель, в причине будет `display/photo carrier score=...%`.

## Как проверить

1. Запусти приложение обычным способом.
2. Покажи в камеру свое реальное лицо и убедись, что обычное распознавание работает.
3. Открой фото лица на телефоне и покажи телефон в камеру так, чтобы телефон был виден целиком или хотя бы пересекался с рамкой лица.
4. Событие должно стать неизвестным/подозрительным, а в описании должен появиться `anti-spoofing` и ненулевой `phone`.

Если телефон все еще проходит:

- уменьши `display_threshold` до `0.22`;
- уменьши `phone_confidence_threshold` до `0.25`;
- уменьши `phone_face_overlap_threshold` до `0.05`;
- оставь `block_spoofed_faces: true`;
- проверь, что в предупреждениях запуска нет сообщения о пропавшем `object_detection_yolox_2022nov_int8.onnx`.

Если живое лицо ошибочно блокируется:

- увеличь `phone_confidence_threshold` до `0.45`;
- увеличь `screen_threshold` до `0.45`;
- временно поставь `block_spoofed_faces: false`, чтобы только собирать предупреждения без блокировки.

## Ограничение

Одна RGB-камера не дает стопроцентной защиты от всех атак. Для дипломного проекта практичная схема такая: ансамбль MiniFASNet, объектный детектор телефона, эвристика экрана, сохранение снимков подозрительных событий и ручная проверка оператором.
