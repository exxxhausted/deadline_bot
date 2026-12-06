@echo off
rem Перерисовка диаграмм после правки .dot-файлов.
rem Требуется Graphviz в PATH (dot.exe).
cd /d "%~dp0"

dot -Tpng -Gdpi=220 wbs.dot -o wbs.png
dot -Tsvg wbs.dot -o wbs.svg
dot -Tpng -Gdpi=220 obs.dot -o obs.png
dot -Tsvg obs.dot -o obs.svg

echo.
echo Готово: wbs.png, wbs.svg, obs.png, obs.svg
pause
