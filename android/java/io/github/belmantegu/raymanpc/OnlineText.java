package io.github.belmantegu.raymanpc;

import java.util.Map;

/** The Online screens' texts (OnlineMenu, NetLobby's statuses) in MenuText's languages: French, German, Spanish,
 * Italian, Dutch, Portuguese, Polish, Russian (English is the key). */
final class OnlineText {
    private static boolean done;
    static synchronized void add() {
        if (done) return;
        done = true;
        Map<String, String[]> m = MenuText.I18N;
        m.put("Online (beta)", new String[] {"En ligne (bêta)", "Online (Beta)", "En línea (beta)", "Online (beta)", "Online (bèta)", "Online (beta)", "Online (beta)", "Онлайн (бета)"});
        m.put("Your name", new String[] {"Votre nom", "Dein Name", "Tu nombre", "Il tuo nome", "Je naam", "Seu nome", "Twoja nazwa", "Ваше имя"});
        m.put("Up to 4 players, each with their own game", new String[] {"Jusqu'à 4 joueurs, chacun avec son jeu", "Bis zu 4 Spieler, jeder mit seinem Spiel",
            "Hasta 4 jugadores, cada uno con su juego", "Fino a 4 giocatori, ognuno col suo gioco", "Tot 4 spelers, elk met een eigen spel",
            "Até 4 jogadores, cada um com o seu jogo", "Do 4 graczy, każdy ze swoją grą", "До 4 игроков, у каждого своя игра"});
        m.put("Make a room", new String[] {"Créer un salon", "Raum erstellen", "Crear sala", "Crea stanza", "Kamer maken", "Criar sala", "Utwórz pokój", "Создать комнату"});
        m.put("Join a room", new String[] {"Rejoindre un salon", "Raum beitreten", "Entrar en una sala", "Entra in una stanza", "Kamer betreden", "Entrar numa sala", "Dołącz do pokoju", "Войти в комнату"});
        m.put("Back", new String[] {"Retour", "Zurück", "Volver", "Indietro", "Terug", "Voltar", "Wróć", "Назад"});
        m.put("Your room", new String[] {"Votre salon", "Dein Raum", "Tu sala", "La tua stanza", "Jouw kamer", "Sua sala", "Twój pokój", "Ваша комната"});
        m.put("you", new String[] {"vous", "du", "tú", "tu", "jij", "você", "ty", "вы"});
        m.put("waiting...", new String[] {"en attente...", "wartet...", "esperando...", "in attesa...", "wachten...", "esperando...", "czekam...", "ожидание..."});
        m.put("free", new String[] {"libre", "frei", "libre", "libero", "vrij", "vaga livre", "wolne", "свободно"});
        m.put("How to join", new String[] {"Comment rejoindre", "So tritt man bei", "Cómo entrar", "Come entrare", "Zo doe je mee", "Como entrar", "Jak dołączyć", "Как войти"});
        m.put("Same network: the room shows up", new String[] {"Même réseau : le salon apparaît", "Gleiches Netz: der Raum erscheint", "Misma red: la sala aparece",
            "Stessa rete: la stanza appare", "Zelfde netwerk: de kamer verschijnt", "Mesma rede: a sala aparece", "Ta sama sieć: pokój pojawi się", "Одна сеть: комната появится"});
        m.put("by itself in Join a room", new String[] {"tout seul dans Rejoindre un salon", "von selbst unter Raum beitreten", "sola en Entrar en una sala",
            "da sola in Entra in una stanza", "vanzelf bij Kamer betreden", "sozinha em Entrar numa sala", "sam w Dołącz do pokoju", "сама в Войти в комнату"});
        m.put("Internet or VPN, by the IP:", new String[] {"Internet ou VPN, par l'IP :", "Internet oder VPN, über die IP:", "Internet o VPN, por la IP:",
            "Internet o VPN, con l'IP:", "Internet of VPN, via het IP:", "Internet ou VPN, pelo IP:", "Internet lub VPN, przez IP:", "Интернет или VPN, по IP:"});
        m.put("Start", new String[] {"Commencer", "Starten", "Empezar", "Inizia", "Beginnen", "Começar", "Zacznij", "Начать"});
        m.put("Close the room", new String[] {"Fermer le salon", "Raum schließen", "Cerrar sala", "Chiudi stanza", "Kamer sluiten", "Fechar sala", "Zamknij pokój", "Закрыть комнату"});
        m.put("players: Start when you like", new String[] {"joueurs : Commencer quand vous voulez", "Spieler: Starten, wann du willst", "jugadores: Empezar cuando quieras",
            "giocatori: Inizia quando vuoi", "spelers: Beginnen wanneer je wilt", "jogadores: quando quiser, Começar", "graczy: Zacznij, kiedy chcesz", "игроков: Начать, когда захотите"});
        m.put("Waiting for someone to join...", new String[] {"En attente d'un joueur...", "Warte auf Mitspieler...", "Esperando a que alguien entre...", "In attesa di qualcuno...",
            "Wachten op iemand...", "Esperando alguém entrar...", "Czekam, aż ktoś dołączy...", "Ждём, пока кто-то войдёт..."});
        m.put("Room of", new String[] {"Salon de", "Raum von", "Sala de", "Stanza di", "Kamer van", "Sala de", "Pokój", "Комната"});
        m.put("Type the IP", new String[] {"Saisir l'IP", "IP eingeben", "Escribir la IP", "Scrivi l'IP", "IP invoeren", "Digitar IP", "Wpisz IP", "Ввести IP"});
        m.put("Looking for rooms on your network...", new String[] {"Recherche de salons sur votre réseau...", "Suche Räume in deinem Netz...", "Buscando salas en tu red...",
            "Cerco stanze nella tua rete...", "Kamers zoeken op je netwerk...", "Procurando salas na sua rede...", "Szukam pokoi w twojej sieci...", "Ищем комнаты в вашей сети..."});
        m.put("Host's IP", new String[] {"IP de l'hôte", "IP des Hosts", "IP del anfitrión", "IP dell'host", "IP van de host", "IP do host", "IP hosta", "IP хоста"});
        m.put("Join", new String[] {"Rejoindre", "Beitreten", "Entrar", "Entra", "Meedoen", "Entrar", "Dołącz", "Войти"});
        m.put("You are in!", new String[] {"Vous y êtes !", "Du bist drin!", "¡Ya estás dentro!", "Sei dentro!", "Je bent binnen!", "Você entrou!", "Jesteś w środku!", "Вы вошли!"});
        m.put("Connecting...", new String[] {"Connexion...", "Verbinde...", "Conectando...", "Connessione...", "Verbinden...", "Conectando...", "Łączenie...", "Подключение..."});
        m.put("Waiting for the host", new String[] {"En attente de l'hôte", "Warte auf den Host", "Esperando al anfitrión", "In attesa dell'host", "Wachten op de host",
            "Esperando o host", "Czekam na hosta", "Ждём хоста"});
        m.put("to start the game", new String[] {"pour commencer la partie", "zum Starten", "para empezar la partida", "per iniziare la partita", "om te beginnen",
            "começar a partida", "aby zacząć grę", "чтобы начать игру"});
        m.put("Leave the room", new String[] {"Quitter le salon", "Raum verlassen", "Salir de la sala", "Esci dalla stanza", "Kamer verlaten", "Sair da sala", "Opuść pokój", "Выйти из комнаты"});
        m.put("Everyone ready!", new String[] {"Tout le monde est prêt !", "Alle bereit!", "¡Todos listos!", "Tutti pronti!", "Iedereen klaar!", "Todos prontos!", "Wszyscy gotowi!", "Все готовы!"});
        m.put("Here we go!", new String[] {"C'est parti !", "Los geht's!", "¡Vamos!", "Si parte!", "Daar gaan we!", "Vamos lá!", "Zaczynamy!", "Поехали!"});
        m.put("Every game starts together", new String[] {"Tous les jeux démarrent ensemble", "Alle Spiele starten zusammen", "Todos los juegos empiezan juntos",
            "Tutti i giochi partono insieme", "Alle spellen starten samen", "Todos os jogos começam juntos", "Wszystkie gry startują razem", "Все игры начинаются вместе"});
        m.put("Port 7777 in use", new String[] {"Port 7777 occupé", "Port 7777 belegt", "Puerto 7777 ocupado", "Porta 7777 occupata", "Poort 7777 bezet", "Porta 7777 ocupada", "Port 7777 zajęty", "Порт 7777 занят"});
        m.put("Room closed", new String[] {"Salon fermé", "Raum geschlossen", "Sala cerrada", "Stanza chiusa", "Kamer gesloten", "Sala fechada", "Pokój zamknięty", "Комната закрыта"});
        m.put("Wait for someone to join", new String[] {"Attendez qu'un joueur rejoigne", "Warte, bis jemand beitritt", "Espera a que alguien entre", "Aspetta che qualcuno entri",
            "Wacht tot iemand meedoet", "Espere alguém entrar", "Poczekaj, aż ktoś dołączy", "Дождитесь игрока"});
        m.put("Cannot look for rooms", new String[] {"Impossible de chercher des salons", "Kann keine Räume suchen", "No se pueden buscar salas", "Impossibile cercare stanze",
            "Kan geen kamers zoeken", "Não dá para procurar salas", "Nie można szukać pokoi", "Не удаётся искать комнаты"});
        m.put("Could not connect", new String[] {"Connexion impossible", "Keine Verbindung", "No se pudo conectar", "Connessione non riuscita", "Kon niet verbinden",
            "Não conectou", "Nie udało się połączyć", "Не удалось подключиться"});
        m.put("The room is full", new String[] {"Le salon est plein", "Der Raum ist voll", "La sala está llena", "La stanza è piena", "De kamer is vol", "A sala está cheia", "Pokój jest pełny", "Комната заполнена"});
        m.put("The host closed the room", new String[] {"L'hôte a fermé le salon", "Der Host hat den Raum geschlossen", "El anfitrión cerró la sala", "L'host ha chiuso la stanza",
            "De host heeft de kamer gesloten", "O host fechou a sala", "Host zamknął pokój", "Хост закрыл комнату"});
    }
}
