// Formula columns of the lists («στήλες με τύπους»), like a spreadsheet's.
//
// Every list can get extra columns made from its own columns. On screen the columns are lettered A, B, C... in the order
// the list shows them, like Excel; a formula is typed with letters or names: «E * C», «ROUND(D / 1,24; 2)»,
// «IF(C > 100; "μεγάλο"; "μικρό")», «LEN(B)», «[Τιμή] - [Κόστος]», «C / SUM(C:C)».
//
// A formula is SAVED with the columns' names ([Τιμή]), never their letters, so moving a column on screen changes the
// letters the formula is shown with but never its result (like Excel moving a column). Renaming a formula column renames
// it in every formula that uses it.
//
// The columns belong to the app, never to the database: they are kept in sheets.ini (next to columns.ini) per list, and
// the list shows them whatever rows it is given (every partner's card shows the partners table's formula columns).
// They are drawn after the list's own columns, in the spreadsheet view, and go out with the Excel export.
#pragma once
#include <map>
#include <string>
#include <vector>

struct SheetVal; struct SheetRefs;
struct SheetCol {
    std::string name, expr;      // expr: as saved, columns by [name]
    unsigned color = 0;          // IM_COL32 of the column's cells (0 = none)
    int fmt = 0;                 // 0 automatic, 1 €, 2 whole number, 3 two decimals
    bool legacy = false;         // read from an old sheets.ini: expr still has letters in the list's definition order
};
static const char* const kSheetFmtNames[4] = { "Αυτόματη", "Ποσό (€)", "Ακέραιος", "Δύο δεκαδικά" };

void SheetLoad(const std::string& path);                  // at start (sheets.ini)
void SheetSave();                                          // after any change
std::vector<SheetCol>& SheetColsOf(const std::string& listId);
// The table's own row total (the Σ column), as a formula of the row like a formula column: [Τρέχον αποθεματικό] + [Οφειλές].
// Empty: the list's default (the amount columns that add up). Kept in sheets.ini; used whenever the sums are on.
std::string& SheetRowSumOf(const std::string& listId);
// Free cells of the sheet, under the rows (like Excel's empty cells): place "row,col" (row 0 = the first line under the
// list, col = the letter's index) -> what was written: a text, a number, or a formula starting with = (whole columns:
// =SUM(C:C), =AVERAGE([Τιμή]:[Τιμή]), =MAX(D:D) - MIN(D:D)). Kept in sheets.ini.
std::map<std::string, std::string>& SheetCellsOf(const std::string& listId);
// a free cell's value: its text, or its formula worked out over the whole list
SheetVal SheetCellValue(const std::string& written, const SheetRefs& refs, const std::vector<SheetCol>& cols, const std::vector<std::vector<std::string>>& rows);
int SheetGen();                                            // changes whenever any formula column changes
void SheetTouch();                                         // a formula column changed: recompute and save

std::string SheetLetter(int i);                            // 0 -> A, 25 -> Z, 26 -> AA

// What a formula can refer to: the list's own columns (their letters and names) and the formula columns before it.
struct SheetRefs {
    std::vector<int> logical;            // the list's columns that have a letter, in letter order (their logical index)
    std::vector<std::string> names;      // their names, same order
};
struct SheetVal { std::string text, err; double num = 0; bool isNum = false; };

// Letters <-> names. ToNames: what the user typed -> what is saved; ToLetters: what is saved -> what is shown.
std::string SheetToNames(const std::string& expr, const SheetRefs& refs, const std::vector<SheetCol>& cols);
std::string SheetToLetters(const std::string& expr, const SheetRefs& refs, const std::vector<SheetCol>& cols);
// "" when the formula (saved form) of column `self` is right; else why not, in Greek (unknown column or function, a
// column after it, wrong number of arguments, a missing parenthesis...). Data problems (a division by 0 in one row) are
// not checked here: they show in their cell.
std::string SheetCheck(const std::string& expr, const SheetRefs& refs, const std::vector<SheetCol>& cols, int self);
// "" when `name` can be the name of formula column `self`; else why not
std::string SheetCheckName(const std::string& name, const SheetRefs& refs, const std::vector<SheetCol>& cols, int self);
// a formula column renamed: every formula that used [from] now uses [to]
void SheetRenameRefs(std::vector<SheetCol>& cols, const std::string& from, const std::string& to);
// the formula columns whose formula uses column `name`
std::vector<std::string> SheetUsersOf(const std::vector<SheetCol>& cols, const std::string& name);

// The values of a list's formula columns, row by row. `rows` are ALL the list's rows (cells by logical column): a
// whole-column range (C:C) adds them all up, whatever page is shown. Each row is worked out once, when asked.
class SheetCalc {
public:
    SheetCalc(const SheetRefs& refs, const std::vector<SheetCol>& cols, const std::vector<std::vector<std::string>>& rows);
    const std::vector<SheetVal>& Row(size_t i);                       // every formula column of row i
    const SheetVal& Get(size_t i, int k);                             // formula column k of row i
    const std::vector<SheetVal>& Column(int letterIdx);              // a whole column (for C:C)
    const SheetRefs& refs; const std::vector<SheetCol>& cols; const std::vector<std::vector<std::string>>& rows;
private:
    std::vector<std::vector<SheetVal>> memo_;
    std::map<int, std::vector<SheetVal>> ranges_;
};

// a cell as shown -> its number (money, decimals with comma, thousands with dot); false for text, dates, blanks
bool SheetNumber(const std::string& shown, double& v);
std::string SheetFormat(double v, int fmt);

// The functions a formula can use: for the help window and the suggestions while typing.
struct SheetFnInfo {
    const char* name;        // SUM
    const char* args;        // (αριθμοί ή στήλη C:C; ...)
    const char* cat;         // Αριθμοί / Στήλες / Κείμενα / Λογικά / Ημερομηνίες
    const char* desc;        // what it does, in Greek
    const char* example;     // SUM(C; D; E)
    const char* words;       // other words people look for it with (Greek and English): "άθροισμα σύνολο total add"
};
const std::vector<SheetFnInfo>& SheetFunctions();
const SheetFnInfo* SheetFindFunction(const std::string& name);
// for an unknown name (SIZE, ΜΗΚΟΣ, SING): the function meant, or nullptr
const SheetFnInfo* SheetGuessFunction(const std::string& word);
// lower case, accents removed (Greek and Latin), for searching
std::string SheetFold(const std::string& s);
// the short help text (how to refer to columns, operators)
const char* SheetHelp();
