NAME = parser_test

CXX = c++
CXXFLAGS = -Wall -Wextra -Werror -std=c++98 -fsanitize=address -I../config -I../cgi -I../http

SRCS = main.cpp HttpRequest.cpp HttpResponse.cpp FileUtils.cpp \
       GetHandler.cpp PostHandler.cpp DeleteHandler.cpp \
       ../config/ConfigFileParsing.cpp ../config/Server.cpp ../config/Location.cpp \
       ../cgi/CGI.cpp ../cgi/Session.cpp

OBJS = $(SRCS:.cpp=.o)
HEADERS = HttpRequest.hpp HttpResponse.hpp FileUtils.hpp GetHandler.hpp PostHandler.hpp DeleteHandler.hpp ../config/Server.hpp ../config/Location.hpp

all: $(NAME)

$(NAME): $(OBJS) 
	$(CXX) $(CXXFLAGS) $(OBJS) -o $(NAME)

test: $(NAME)
	./$(NAME)

%.o: %.cpp $(HEADERS)
	$(CXX) $(CXXFLAGS) -c $< -o $@

clean:
	rm -f $(OBJS)

fclean: clean
	rm -f $(NAME)

re: fclean all

.PHONY: all clean fclean re test
