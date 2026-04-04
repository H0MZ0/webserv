#!/usr/bin/env php-cgi
<!DOCTYPE html>
<html>
<head><title>PHP CGI Test</title></head>
<body>
    <h2>PHP CGI Execution Successful!</h2>
    <h3>Received POST Data:</h3>
    <pre>
        <?php
        $raw_post_data = file_get_contents("php://input");
        echo htmlspecialchars($raw_post_data);
        ?>
    </pre>
    <h3>Received GET Data (Query String):</h3>
    <pre><?php echo htmlspecialchars($_SERVER['QUERY_STRING'] ?? ''); ?></pre>
</body>
</html>
