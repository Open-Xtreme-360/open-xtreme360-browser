# Xtreme360 Browser

A plug-in that opens simple web pages in [Xtreme360](https://github.com/Open-Xtreme-360/open-xtreme360), in Full HD.

*Um plug-in que abre páginas simples no Xtreme360, em Full HD.*

**Good for / Bom para:** searches, news, reading / pesquisas, notícias, leitura.
**Not for / Não serve para:** pages that need JavaScript, video, or your bank / páginas que dependem de JavaScript, vídeos, ou seu banco.

| | |
|---|---|
| Left stick / Analógico esquerdo | Cursor |
| Right stick / Analógico direito | Scroll / Rolar |
| **A** · **B** · **RB** | Click · Back · Forward / Clicar · Voltar · Avançar |
| **X** | Address or search / Endereço ou pesquisa |
| **Y** | Keep on the home page / Guardar no início |
| **LT** **RT** | Zoom |
| **BACK** | Xtreme360 |

Safe sites need the console's date to be right. / Sites seguros precisam da data certa no console.

Cookies are forgotten when it closes, and nothing is sent to us.

## Building

On Linux, with Git and Podman:

```bash
git clone --recurse-submodules https://github.com/Open-Xtreme-360/open-xtreme360-browser.git
cd open-xtreme360-browser
tools/test.sh       # tests, on the PC
tools/package.sh    # the plug-in, in dist/
```

| In `src/` | |
|---|---|
| `page` | The page's own thread: loads, lays out and draws it into a picture |
| `container` | What litehtml asks for, answered |
| `painter` | Repeats that picture on the screen, each frame |
| `browser` | The bar, the keyboard, the cursor and the buttons |
| `curl_web`, `images` | The network |
| `main` | The console |

GPL-3.0 or later ([what it's made of](THIRD_PARTY_NOTICES.md)).

An independent project, not affiliated with the console's maker. Trademarks belong to their owners. / Projeto independente, sem vínculo com a fabricante do console. As marcas são dos seus donos. [Terms and privacy](https://open-xtreme-360.github.io/open-xtreme360/legal/) / [Termos e privacidade](https://open-xtreme-360.github.io/open-xtreme360/legal/)
