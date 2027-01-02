# Scarlett Launcher: guia do jogador

Um programa para Windows que instala os ports do jogo, cuida dos mods e dos seus jogos salvos e entra nos servidores da comunidade. É de código aberto (`Apache-2.0`). In English: [USER_GUIDE.md](USER_GUIDE.md).

> **Aviso legal:** o Scarlett Launcher não traz nem baixa arquivos do jogo. Você precisa da sua própria cópia, obtida legalmente, com `game_scarlett_master.exe` e os arquivos `.rpf`.

## 1. O que é preciso
- Windows 10 ou 11 de 64 bits. O resto vem dentro do programa.
- Microsoft WebView2, para o menu dentro do jogo e as páginas dos servidores. O launcher avisa se faltar e o instala.

## 2. A primeira vez
1. Abra **ScarlettLauncher.exe** e olhe a página **Início**: o launcher procura o `game_scarlett_master.exe` sozinho, e também dá para escolher a pasta.
2. Vá a **Ports**. A lista é a classificação do **PortWatch VI**, com os que combinam com a sua placa de vídeo primeiro. Clique em um para ver como ele roda para outros jogadores e do que precisa. Um port que já está no seu PC é usado onde está: veja [INSTALLED_PORTS.md](INSTALLED_PORTS.md), em inglês.
3. Clique em **Instalar**. O launcher confere o SHA-256 quando o autor o publica, e não toca nas pastas `data/`, `mods/` e `cache/`.
4. Na primeira vez, use **Preparar o jogo** em **Início** se o cache de shaders estiver vazio. Demora, mas só acontece uma vez.

## 3. Vídeo, idioma e jogos salvos
- Em **Configurações > Hardware, jogos salvos e menu** o launcher reconhece a sua placa de vídeo, recomenda os ajustes para ela e escolhe o monitor.
- Ali também se fazem backups `.zip` dos jogos salvos, com a data.
- O **idioma** é o do Windows, e se muda em **Configurações > Geral e tela**: português, inglês ou espanhol. Outro idioma entra como um arquivo `locales/<código>.json`.

## 4. Mods
- Em **Mods** você instala os da lista, com o SHA-256 conferido, ou os seus (`.zip`, `.asi`, `.dll` e scripts). Cada um se liga e desliga sem apagar nada.
- Um **modpack** guarda um conjunto de mods com um nome, e pode ser ligado a um servidor.
- Se o jogo não abrir, experimente o modo seguro: ele abre o jogo sem mods e sem desinstalar nenhum.

## 5. Servidores
- Escreva o código que um amigo lhe der, como `K2YB-RHVP-ECR9`, para entrar no servidor dele sem o endereço e sem que ninguém abra portas. O launcher precisa ficar aberto enquanto você joga.
- Em **Online / Co-Op > Servidores**, a lista fica à esquerda e o servidor que você escolhe aparece grande ao lado, com a foto dele atrás da página. Um clique escolhe e dois cliques entram. Uma foto em preto e branco é um servidor que não responde.
- **Entrar com um código** também aceita um endereço (`IP:porta`), salva um servidor na sua lista e procura servidores na sua rede.
- O seu nome, o seu personagem, as teclas e a voz ficam em **Seu perfil e teclas**, na mesma página.
- Antes de entrar você vê as regras, os links e os mods que o servidor pede. O launcher baixa os que faltam e confere cada um.
- O launcher lembra a chave de cada servidor. Se um dia o servidor do mesmo endereço tiver outra, ele pergunta antes de enviar qualquer coisa: talvez o dono o tenha instalado de novo, ou talvez seja outro servidor.
- Quando um servidor avisa que vai reiniciar, o jogo fica aberto e você volta sozinho assim que ele estiver no ar. Isso se desliga em **Configurações > Hardware, jogos salvos e menu**.
- Para testar um servidor como dois jogadores com um só PC, veja [TWO_GAMES.md](TWO_GAMES.md), em inglês.

### O menu dentro do jogo (F1)
Aperte **F1** no jogo, também quando joga sozinho.

| Aba | O que tem |
|---|---|
| **Servidores** | A mesma lista do launcher, com a gente que há e o ping, os seus favoritos e os últimos em que você jogou, um campo para procurar ou escrever um endereço ou um código, e **Jogo rápido**, que procura um servidor com gente e bom ping e tenta até três. |
| **Configurações** | A voz (o microfone com uma barra de nível, o ruído, o volume, até onde você ouve), o seu volante se houver um, a privacidade e o idioma. O que você muda vale na hora. |
| **Teclas** | Todas as teclas da Scarlett e dos recursos do servidor em que você está. Enter muda uma, Delete a tira e Backspace devolve a de sempre. Com as setas para os lados se mudam os botões do controle. |
| **Console** | O que o plugin escreve no registro, e uma linha para dar qualquer comando, como `/bug o carro sumiu`. |

- **Para entrar em um servidor, o launcher precisa estar aberto**: só ele tem a sua identidade. Se estiver fechado, o menu avisa. As configurações, as teclas e o console funcionam sem ele.
- Quando um servidor tem arquivos que ainda não estão no seu PC, o jogo diz quantos são e quanto ocupam antes de baixá-los.
- `/menu` no chat abre o menu, `/menu off` o deixa sem tecla e `/menu on` a devolve. Se ele não responder, **Shift+Esc** o fecha.

### A voz
Segure **V** para falar com quem está perto e **B** para falar no rádio. F9 muda entre sussurrar, falar e gritar nos servidores que têm isso. `/mic` escolhe o microfone.

### Controles
Os controles de Xbox, PlayStation (DualShock 4 e DualSense) e Switch Pro funcionam nos menus da Scarlett e nas páginas dos servidores, por USB ou Bluetooth e sem outro programa. Os menus escrevem os botões como estão no seu.

- **Falar**: segure **RB** ou **R1** e para baixo no direcional. Isso se muda em **F1 > Teclas**, ao lado da tecla para falar, ou no launcher.
- Enquanto um menu está aberto, o personagem não ouve o controle.
- `/pad` diz qual está sendo lido. `/pad off` deixa os de PlayStation e Switch só para o jogo, e `/pad on` os traz de volta.
- Quem entrega o controle ao jogo é o port. Se o seu não mexe o personagem, olhe a configuração de controles do port.
- Um controle de Switch por USB só fala quando o port o acorda. Se os nossos menus não o ouvirem, use o Bluetooth.

### Volantes
Conecte-o, também no meio do jogo, e entre em um carro em um servidor. Ele dirige, e os pedais, a embreagem, o freio de mão e os botões funcionam. Os volantes são lidos com o DirectInput, que já vem com o Windows: não precisa de outro programa, só do driver do fabricante.

- **Na primeira vez**, abra **F1 > Configurações > Volante > Ajustá-lo**. Ele pede para você girá-lo para a esquerda e pisar em cada pedal, um depois do outro. O G29, o G920 e o G923 da Logitech já conhecem os seus pedais e podem dirigir sem isso.
- No mesmo lugar há barras que se mexem com o volante e os pedais, quanto é preciso girá-lo, a zona morta, que botão faz o quê, e a **força**.
- **A força** puxa para o centro, mais quanto mais rápido você vai, fica leve quando as rodas da frente derrapam ou estão no ar, e faz você sentir uma batida. Ela começa baixa: aumente pouco a pouco, porque alguns volantes podem machucar a mão. Em zero o motor não se mexe.
- Na primeira vez, deixe o carro parado e as mãos fora do volante por alguns segundos. Ele se mexe um pouco sozinho para ver para que lado o motor empurra. Até saber, não há força.
- Ele só dirige carros, motos e barcos. A pé, em um avião, em um menu, no chat ou com outra janela na frente ele não faz nada, e o motor para.
- **Graus do seu volante** tem que ser o mesmo número que no programa do fabricante.
- `/wheel` diz qual está sendo lido, `/wheel force 30` muda a força, `/wheel off` o deixa quieto e `/wheel on` o traz de volta.
- Um volante que o Windows mostra como um controle de Xbox fica para o jogo, para não contar duas vezes. Muitos têm uma chave ou um botão para escolher o modo PC, que é o que tem força.

## 6. Ter o seu próprio servidor
Use o **Scarlett Server**, que não precisa do jogo nem de uma placa de vídeo boa. O guia dele em português é o [SERVIDOR_PT.md](https://github.com/JAlquezar/ScarlettServer/blob/main/docs/SERVIDOR_PT.md).
