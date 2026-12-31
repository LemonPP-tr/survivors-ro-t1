# Survivors RO 服事選卡助手

Windows GUI 工具：自動辨識升級選卡畫面，依優先排序顯示選第幾格，
可選擇自動按英文鍵盤上方數字鍵 1~4 選卡。

## 下載
到右邊 **Releases** 下載 `AcolyteCardPicker-win-x64.zip`，
解壓縮後點兩下 `AcolyteCardPicker.exe`（圖示已內嵌，單一 exe 即可）。

## 功能
- 畫面自適應：視窗大小 / F11 全螢幕 / 書籤列都不用設定
- 左邊服事職業技能排列（6 個）、右邊通用技能排列（9 個）
- 排序可拖曳，技能名稱後標【職業】/【通用】與效果類型
- 自動選卡開關（預設關閉）

## 自行編譯
需要 .NET 8 SDK：
```
dotnet publish -c Release -r win-x64 --self-contained true -p:PublishSingleFile=true -p:IncludeNativeLibrariesForSelfExtract=true -o publish
```
