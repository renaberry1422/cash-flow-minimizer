<?php
// api.php: the bridge between the web page and the C++ program.
// The page sends a request here; this file checks it, runs api.exe, and returns the JSON that api.exe prints.
declare(strict_types=1);                                            // PHP will complain about wrong types instead of guessing
require __DIR__ . '/config.php';                                    // API_EXE, DATA_DIR and DEFAULT_DATASET
header('Content-Type: application/json; charset=utf-8');            // everything we send back is JSON
header('Cache-Control: no-store');                                  // never reuse an old answer
set_time_limit(180);                                                // big datasets can take a few seconds to sort

function out(array $data, int $code = 200) {                        // send a JSON answer and stop
    http_response_code($code);                                      // 200 = fine, 4xx/5xx = problem
    echo json_encode($data, JSON_UNESCAPED_SLASHES);                // the JSON text
    exit;                                                           // nothing else should be printed
}                                                                   // end of out

function fail(string $msg, int $code = 400) {                       // send an error message the page will show
    out(['error' => $msg], $code);                                  // same shape the C++ program uses for errors
}                                                                   // end of fail

$ip = $_SERVER['REMOTE_ADDR'] ?? '';                                // who is asking
if (!in_array($ip, ['127.0.0.1', '::1'], true))                     // only this computer may use the page
    fail('This page only answers requests from this computer (localhost).', 403);   // keeps the XAMPP site private

$action = (string)($_POST['action'] ?? $_GET['action'] ?? '');      // what the page wants to do

if ($action === 'datasets') {                                       // list the data files the page can pick from
    $list = [];                                                     // the answer
    foreach (glob(rtrim(DATA_DIR, '/\\') . '/*.bin') ?: [] as $f)   // every .bin file in the data folder
        $list[] = ['name' => basename($f), 'mb' => round(filesize($f) / 1048576, 1)];   // file name and size
    usort($list, fn($a, $b) => $a['mb'] <=> $b['mb']);              // smallest first
    out(['datasets' => $list, 'default' => DEFAULT_DATASET, 'dir' => DATA_DIR]);   // send the list
}                                                                   // end of the datasets action

// For each command: which extra values are allowed and what they must look like.
// 'int' = digits only, 'dec' = a number such as 12.50, an array = one of the listed words.
$specs = [
    'info'   => [],                                                 // no extra values
    'stats'  => [],                                                 // no extra values
    'settle' => ['limit' => 'int'],                                 // how many payments to show
    'sort'   => ['field' => ['amount', 'time'], 'order' => ['asc', 'desc'], 'limit' => 'int'],
    'search' => ['mode' => ['owes', 'owed'], 'cuny' => 'int', 'limit' => 'int'],
    'lookup' => ['id' => 'int'],                                    // the transaction id
    'add'    => ['from' => 'int', 'to' => 'int', 'dollars' => 'dec', 'cat' => 'int'],
    'list'   => ['offset' => 'int', 'limit' => 'int'],              // one page of the data
    'added'  => [],                                                 // the transactions added through the page
    'delete' => ['id' => 'int'],                                    // delete ONE added transaction
];
$optional = ['limit', 'offset'];                                    // values the page may leave out
if (!isset($specs[$action])) fail('Unknown action.');               // anything else is refused
if (in_array($action, ['add', 'delete'], true) && ($_SERVER['REQUEST_METHOD'] ?? '') !== 'POST')
    fail('This action must be sent with POST.', 405);               // changing data needs POST

$dataset = (string)($_POST['dataset'] ?? $_GET['dataset'] ?? DEFAULT_DATASET);   // which data file
if (!preg_match('/^[A-Za-z0-9_.-]+\.bin$/', $dataset)) fail('Bad data file name.');   // no folders, no odd characters
$dataPath = rtrim(DATA_DIR, '/\\') . '/' . $dataset;                // full path to the file
if (!is_file($dataPath)) fail("Data file not found: $dataPath. Generate it first (see the README).");   // missing file
if (!is_file(API_EXE)) fail('api program not found at ' . API_EXE . '. Build it first with "bash build.sh" and check config.php.');   // not compiled yet

$args = [];                                                         // the key=value words for api.exe
foreach ($specs[$action] as $key => $rule) {                        // check every allowed value
    $val = $_POST[$key] ?? $_GET[$key] ?? null;                     // what the page sent
    if ($val === null || $val === '') {                             // nothing sent
        if (in_array($key, $optional, true)) continue;              // fine for optional values
        fail("Missing value: $key.");                               // otherwise it is an error
    }                                                               // end of the missing-value branch
    $val = trim((string)$val);                                      // remove stray spaces
    if (is_array($rule)) { $ok = in_array($val, $rule, true); }     // must be one of the listed words
    elseif ($rule === 'int') { $ok = preg_match('/^\d{1,12}$/', $val) === 1; }   // digits only
    else { $ok = preg_match('/^\d{1,9}(\.\d{1,4})?$/', $val) === 1; }   // a plain decimal number
    if (!$ok) fail("Invalid value for $key.");                      // reject anything else
    $args[] = "$key=$val";                                          // pass it on
}                                                                   // end of the checks

$cmd = array_merge([API_EXE, $dataPath, $action], $args);           // program, data file, command, extra values (no shell is involved)
$proc = proc_open($cmd, [1 => ['pipe', 'w'], 2 => ['pipe', 'w']], $pipes);   // start api.exe and capture what it prints
if (!is_resource($proc)) fail('Could not start api.exe.', 500);     // PHP could not run it
$stdout = stream_get_contents($pipes[1]);                           // the JSON answer
$stderr = stream_get_contents($pipes[2]);                           // any error text
fclose($pipes[1]); fclose($pipes[2]);                               // close the pipes
proc_close($proc);                                                  // wait for api.exe to finish

$decoded = json_decode($stdout, true);                              // make sure it really is JSON
if (!is_array($decoded)) fail('api.exe did not return JSON. ' . trim($stderr ?: substr($stdout, 0, 300)), 500);   // something went wrong inside
echo $stdout;                                                       // pass the C++ answer straight through
