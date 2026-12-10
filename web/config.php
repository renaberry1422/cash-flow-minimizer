<?php
// config.php: the only file you may need to edit. It tells the web page where your compiled C++ program and data files are.
// Use forward slashes (C:/...) even on Windows; PHP accepts them and they avoid escaping problems.

// Full path to the compiled api program (built with:  bash build.sh  in the MSYS2 UCRT64 window).
define('API_EXE', getenv('CASHFLOW_API') ?: 'C:/cashflow/cash-flow-minimizer/bin/api.exe');

// Folder that holds the generated .bin data files (club_1k.bin, club_full.bin, ...).
define('DATA_DIR', getenv('CASHFLOW_DATA') ?: 'C:/cashflow/cash-flow-minimizer/data');

// The data file selected when the page first opens (must exist in DATA_DIR).
define('DEFAULT_DATASET', 'club_full.bin');
