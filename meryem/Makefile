NAME = webserver

SRCS = ConfigFileParsing.cpp Server.cpp Location.cpp main.cpp \
       #SAID/HttpRequest.cpp SAID/HttpResponse.cpp

OBJS = $(SRCS:.cpp=.o)

CXX = c++

CXXFLAGS = -Wall -Wextra -Werror -std=c++98 -fsanitize=address

all : $(NAME)

$(NAME) : $(OBJS)
	$(CXX) $(CXXFLAGS) $(OBJS) -o $(NAME)

clean :
	rm -rf $(OBJS)

fclean : clean
	rm -rf $(NAME)

re : fclean all

.SECONDARY : $(OBJS)