#include <iostream>
#include "quiz/Performance.h"
#include "quiz/QuizMaker.h"
#include "quiz/QuizRequest.h"
#include "rag/Library.h"
#include "quiz/ShortAnswer.h"
#include "rag/TopicGraph.h"
#include "rag/AnswerEngine.h"
#include "storage/Storage.h"

void runQuiz(QuizMaker& maker, Performance& performance, const QuizRequest& request) {
    vector<string> weak = performance.weakTopics();
    if (request.onlyWeak && weak.empty()) {
        cout << "You have no weak topics yet. Say \"quiz me\" to practise everything.\n";
        return;
    }
    vector<QuizItem> quiz = maker.makeQuiz(request.count, request.topics, weak, request.onlyWeak);
    if (quiz.empty()) {
        cout << "Your notes do not have enough about this for a quiz.\n";
        return;
    }
    if ((int)quiz.size() < request.count)
        cout << "Your notes have enough for " << quiz.size() << " question(s) on this.\n";

    int score = 0;
    for (size_t i = 0; i < quiz.size(); i++) {
        const QuizItem& q = quiz[i];
        cout << "\nQ" << i + 1 << ". " << q.text << "\n";
        for (size_t j = 0; j < q.options.size(); j++)
            cout << "  " << (char)('A' + j) << ") " << q.options[j] << "\n";

        string reply;
        cout << "Your answer: ";
        if (!getline(cin, reply)) return;
        bool isCorrect = !reply.empty() && toupper((unsigned char)reply[0]) == 'A' + q.correct;
        performance.record(q.topic, isCorrect);
        if (!performance.save()) cout << "Could not save your result.\n";
        if (isCorrect) {
            cout << "Correct!\n";
            score++;
        } else {
            cout << "Wrong. The answer is " << (char)('A' + q.correct) << ") "
                 << q.options[q.correct] << "\n";
        }
    }
    cout << "\nScore: " << score << "/" << quiz.size() << "\n\n";
    performance.print();
}

void runShortQuiz(QuizMaker& maker, Performance& performance, const QuizRequest& request) {
    vector<string> weak = performance.weakTopics();
    vector<ShortQuestion> quiz =
        maker.makeShortQuestions(request.count, request.topics, weak, request.onlyWeak);
    if (quiz.empty()) {
        cout << "I could not find short questions for this.\n";
        return;
    }
    if ((int)quiz.size() < request.count)
        cout << "Your notes have enough for " << quiz.size() << " short question(s) on this.\n";

    int total = 0;
    for (size_t i = 0; i < quiz.size(); i++) {
        const ShortQuestion& q = quiz[i];
        cout << "\nQ" << i + 1 << ". Explain \"" << q.subject << "\" in one or two sentences.";
        if (q.topic != q.subject) cout << " (topic: " << q.topic << ")";
        cout << "\nYour answer: ";

        string reply;
        if (!getline(cin, reply)) return;
        ShortResult result = evaluateAnswer(q.subject, q.fromNotes, reply);
        total += result.percent;
        performance.record(q.topic, result.isCorrect());
        if (!performance.save()) cout << "Could not save your result.\n";

        cout << (result.isCorrect() ? "Good" : result.percent >= 30 ? "Partly correct" : "Not enough")
             << ": " << result.percent << "%\n";
        if (result.percent < 100) {
            cout << "You did not mention: ";
            for (size_t j = 0; j < result.missing.size(); j++)
                cout << (j == 0 ? "" : ", ") << result.missing[j];
            cout << "\n";
        }
        cout << "Your notes say: " << q.fromNotes << "\n";
    }
    cout << "\nAverage: " << total / (int)quiz.size() << "%\n\n";
    performance.print();
}


// "add data/os.txt" starts with "add " -> rest is "data/os.txt"
bool startsWith(const string& message, const string& command, string& rest) {
    if (message.size() <= command.size()) return false;
    for (size_t i = 0; i < command.size(); i++)
        if (tolower((unsigned char)message[i]) != command[i]) return false;
    rest = message.substr(command.size());
    return true;
}
// "What is related to stack?", "path from stack to deadlock", "show topics"
// Returns false if the message is about something else.
bool answerFromGraph(const TopicGraph& graph, const string& message) {
    string text;
    for (const string& word : tokenize(message)) text += (text.empty() ? "" : " ") + word;

    for (const string& phrase : {string("related to "), string("related with "), string("connected to "),
                                 string("connected with "), string("linked to "), string("linked with ")}) {
        size_t start = text.find(phrase);
        if (start == string::npos) continue;
        string topic;  // without words like "the"
        for (const string& word : tokenize(text.substr(start + phrase.size())))
            if (!isStopWord(word)) topic += (topic.empty() ? "" : " ") + word;
        if (graph.find(topic) == -1 && phrase != "related to ") return false;  // let the AI try
        graph.printRelated(topic);
        return true;
    }

    size_t to = text.find(" to ");
    if (text.rfind("path from ", 0) == 0 && to != string::npos && to > 10) {
        graph.printPath(text.substr(10, to - 10), text.substr(to + 4));
        return true;
    }
    if (text == "show topics" || text == "show my topics" || text == "show topic graph") {
        graph.print();
        return true;
    }
    return false;
}


bool isNotesRequest(const string& message) {
    vector<string> words = tokenize(message);
    if (words.empty() || words.size() > 3 || words.back() != "notes") return false;
    return words[0] == "my" || words[0] == "show" || words[0] == "list";
}

void printAnswer(const RagAnswer& answer, const vector<Chunk>& chunks) {
    cout << "StudyRAG: " << answer.text << "\n";
    vector<string> titles;
    for (int id : answer.sources)
        if (find(titles.begin(), titles.end(), chunks[id].title) == titles.end())
            titles.push_back(chunks[id].title);
    for (size_t i = 0; i < titles.size(); i++)
        cout << (i == 0 ? "Notes used: " : ", ") << titles[i];
    if (!titles.empty()) cout << "\n";
}

int main() {
    Library library("data/chunks.bin");
    SearchIndex index;
    index.build(library.all());
    PythonModel model;
    AnswerEngine engine(library.all(), index, model);
    QuizMaker maker(library.all());
    Performance performance("data/performance.bin");
    TopicGraph graph;
    graph.build(maker.topicSentences(), maker.topicList(), library.all());

    library.print();
        cout << "\nThings you can type:\n"
         << "  Any question             e.g. what is a stack?\n"
         << "  make a quiz on <topic>   e.g. make a quiz on linked list\n"
         << "  ask me short questions   e.g. ask me 3 short questions on stack\n"
         << "  show my performance      see your weak topics\n"
         << "  related to <topic>       e.g. what is related to stack?\n"
         << "  path from <a> to <b>     e.g. path from stack to deadlock\n"
         << "  show topics              see how your topics connect\n"
         << "  add <file>               e.g. add data/os.txt\n"
         << "  remove <name>            e.g. remove os\n"
         << "  show my notes            list your notes\n"
         << "  exit                     close the chat\n";

    string message, rest;
    while (cout << "\nYou: " && getline(cin, message) && message != "exit") {
        if (tokenize(message).empty()) continue;
        bool isAdd = startsWith(message, "add ", rest);
        if (isAdd || startsWith(message, "remove ", rest)) {
            bool changed = isAdd ? library.add(rest) : library.remove(rest);
            if (changed) {  // search and quizzes must see the new notes
                index.build(library.all());
                maker = QuizMaker(library.all());
                graph.build(maker.topicSentences(), maker.topicList(), library.all());
            }
            continue;
        }
        if (isNotesRequest(message)) {
            library.print();
            continue;
        }

        QuizRequest request = readQuizRequest(message);
        if (request.isShort) runShortQuiz(maker, performance, request);
        else if (request.isQuiz) runQuiz(maker, performance, request);
        else if (isPerformanceRequest(message)) performance.print();
        else if (answerFromGraph(graph, message)) continue;
        else printAnswer(engine.ask(message), library.all());
        
    }
}